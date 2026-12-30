// The native producer can reject a lens one XR tick before the new view reaches
// the consumer. Confirm the same camera, a clear menu and the newer view again.
// This is only a hint to acquire a new lease, never a first-person request.
LensCheck CameraRetry(std::uint64_t id, std::uint64_t now) {
    const auto service = g_head.RetryCamera(id, now);
    if (!service || !g_route || !g_head_route || now < g_route->seen_ms || AnotherCamera() ||
        decima::ExplorationMenuClear(g_scene_sites.menu_ui, g_scene_sites.menu_update) != true ||
        !decima::CameraFlagStillEnabled(service)) return LensCheck::Lost;
    if (g_startup_camera.Owns(id)) {
        if (g_dual_id != 1 || CurrentBoardVisit() || !CameraContextClear(g_scene_sites)) return LensCheck::Lost;
        return g_startup_camera.Check(*g_head_route, *g_route, g_last_verified, g_dual, now);
    }
    if (now - g_route->seen_ms > HeadPulse::kFreshnessMs) return LensCheck::Lost;
    const auto state = CheckLens(g_head_route->frame, g_route->frame, g_last_verified);
    if (!g_head_board || state == LensCheck::Lost) return state;
    if (CurrentBoardVisit() != g_head_board || g_route->frame.viewport != g_head_route->frame.viewport) return LensCheck::Lost;
    return g_route->changing() ? LensCheck::Pending : state;
}

void CheckCamera(core::Json& reply, std::uint64_t id, std::uint64_t now) {
    const auto state = CameraRetry(id, now);
    if (g_head_board && state != LensCheck::Lost) reply.Add("board_camera", true);
    if (g_startup_camera.Owns(id) && state != LensCheck::Lost) reply.Add("startup_camera", true);
    if (state == LensCheck::Ready) reply.Add("same_camera", true);
    if (state == LensCheck::Pending) reply.Add("camera_pending", true);
}

bool HeadCommand(const live::Host& host, std::string_view request, char* answer, std::size_t size) {
    // Before the lock, since the weapon check has its own.
    const bool scope = (request.starts_with("head begin ") || request.starts_with("head retry ")) && CarriesScope();
    const std::lock_guard lock(g_lock);
    const auto now = GetTickCount64();
    if (request.starts_with("head sample ")) {
        const auto packet = ParseHeadPacket(request.substr(12));
        core::Json reply;
        if (!packet) reply.Add("ok", false).Add("why", "invalid head sample");
        else {
            const auto result = g_head.Submit(*packet, now);
            reply.Add("ok", result == HeadReply::Accepted);
            if (result == HeadReply::Stale) reply.Add("stale", true);
            else if (result == HeadReply::Expired) {
                reply.Add("expired", true);
                g_startup_camera.Expired(*packet, now);
                CheckCamera(reply, packet->id, now);
            } else if (const auto crouched = g_steady.crouched(QpcSeconds())) reply.Add("crouched", *crouched);
        }
        std::snprintf(answer, size, "%s", reply.Text().c_str());
        return true;
    }

    std::string_view why;
    if (request == "head off") {
        g_head.Cancel("stopped");
    } else if (request.starts_with("head end ")) {
        if (const auto id = ParseHeadId(request.substr(9))) g_head.End(*id, now);
        else why = "head end needs a lease id";
    } else if (request.starts_with("head pulse ") || request.starts_with("head begin ") || request.starts_with("head retry ")) {
        const bool retry = request.starts_with("head retry ");
        const bool streaming = retry || request.starts_with("head begin ");
        auto arguments = request.substr(11);
        if (retry) {
            const auto end = arguments.find(' ');
            const auto id = ParseHeadId(arguments.substr(0, end));
            if (end == std::string_view::npos || !id || (!g_head_board && !g_startup_camera.Owns(*id)) ||
                CameraRetry(*id, now) != LensCheck::Ready) {
                std::snprintf(answer, size, "%s", R"({"ok": false, "why": "camera changed"})");
                return true;
            }
            arguments.remove_prefix(end + 1);
        }
        const auto pulse = streaming ? std::nullopt : ParseHeadPulse(arguments);
        const auto duration = streaming ? ParseHeadDuration(arguments) : std::nullopt;
        if (!pulse && !duration) {
            why = streaming ? "head begin needs milliseconds from 100 to 120000"
                            : "head pulse needs yaw pitch roll right up forward and milliseconds within 5 deg, 0.05 m and 100-2000 ms";
        }
        else if (g_head.Active(now)) why = "a head request is already active or returning to neutral";
        else if (!g_armed || !(g_build_generation & 1U) || !g_route ||
                 now - g_route->seen_ms > HeadPulse::kFreshnessMs) {
            why = "start view and view build, then wait for a matching single view";
        } else if (g_head_route && !ScopeGate::Begins(g_route->frustum.right, g_head_route->frustum.right, scope)) {
            why = "the game is in the scope of a gun";
        } else {
            g_scene_sites = ResolveSceneSites(host);
            if (!HasSceneSites(g_scene_sites)) {
                why = "the first-person or menu hooks are unavailable";
            } else {
                g_head_route = g_route;
                g_head_board = 0;
                g_applied = g_verified = g_last_verified = 0;
                if (retry) g_startup_camera.Renewed(g_head.id(), now);
                if (duration) g_head.Begin(*duration, now);
                else g_head.Start(*pulse, now);
            }
        }
    } else if (request != "head") {
        why = "head, head off, head pulse, or head begin/sample/end";
    }
    const bool fresh = g_route && now - g_route->seen_ms <= HeadPulse::kFreshnessMs;
    const auto route_issue = g_route && !fresh ? "the renderer observation is stale" : g_route_issue;
    core::Json reply;
    reply.Add("ok", why.empty()).Add("id", g_head.id()).Add("why", why)
        .Add("active", g_head.Active(now)).Add("state", g_head.reason())
        .Add("route_ready", fresh).Add("route_issue", route_issue)
        .Add("applied", g_applied).Add("verified_source", g_verified);
    if (request == "head") {
        if (!g_head.Requested() && (!fresh || g_route->changing())) reply.Add("lens_changing", true);
        CheckCamera(reply, g_head.id(), now);
    }
    std::snprintf(answer, size, "%s", reply.Text().c_str());
    return true;
}
