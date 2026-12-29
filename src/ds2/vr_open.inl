// Opening and checking the headset session. Included after its private Output is defined.

const render::SbsSource* VrSession::Output::Bind(const render::RingPicture& next, std::string& error) {
    for (const auto& known : bound) {
        if (known.texture == next.texture && known.color == next.color && known.halves == next.halves) return known.source.get();
    }
    const auto transfer = render::SbsTransferForColorSpace(next.color);
    if (!transfer) {
        error = "the game's picture has no color space that is known";
        return nullptr;
    }
    if (bound.size() >= 16) {
        gpu->Wait();
        bound.clear();
    }
    auto made = next.halves ? blit->Bind(next.texture.Get(), *transfer, error) : blit->BindPlane(next.texture.Get(), *transfer, error);
    if (!made) return nullptr;
    bound.push_back({next.texture, next.color, next.halves, std::move(made)});
    return bound.back().source.get();
}

bool VrSession::Permitted(std::uint64_t now, std::string& error) {
    auto& out = *output_;
    if (now < out.permit_at) return true;
    out.permit_at = now + 1000;
    const auto reply = ports_.ask("simulator");
    if (Has(reply, "\"ok\": true")) return true;
    error = core::JsonString(reply, "why");
    out.own_blamed = false;
    return false;
}

// The panel, with its picture made on the layout's context before the layout's first frame, and warmed once for each tab, so that
// no upload waits inside a frame of the headset later. Without a picture it never opens, and the headset still shows the world.
void VrSession::OpenPanel() {
    auto& out = *output_;
    std::string rehearsal_error;
    auto rehearsals = out.for_player ? std::nullopt : StartingRehearsals(rehearsal_error);
    if (!rehearsal_error.empty() && ports_.log) ports_.log("rehearsals: " + rehearsal_error);
    const auto language = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE
        ? core::UiLanguage::Portuguese : core::UiLanguage::English;
    out.panel = std::make_unique<Panel>(ports_.folder, ports_.log, FileSaver::Write{}, std::move(rehearsals), language);
    if (out.for_player) out.panel->Welcome(language);
    {
        const std::lock_guard lock(panel_lock_);
        panel_ = out.panel.get();
    }
    std::string error;
    auto* const queue = out.own ? out.own->queue() : queue_.Get();
    out.panel_picture = render::PanelPicture::Create(device_.Get(), queue, static_cast<DXGI_FORMAT>(out.session->plan().color_format),
                                                     out.panel->ui().context(), error);
    for (const auto tab : {render::PanelTab::Settings, out.for_player ? render::PanelTab::Guide : render::PanelTab::Run, render::PanelTab::Controls}) {
        if (!out.panel_picture) break;
        out.panel->Lay(tab);
        if (!out.panel_picture->Warm(out.panel->ui().draw_data(), error)) out.panel_picture.reset();
    }
    for (unsigned left = 1; out.panel_picture && left <= VrPhoto::kSoonMs / 1000; ++left) {
        out.panel->ui().PhotoCount(left);
        if (!out.panel_picture->Warm(out.panel->ui().draw_data(), error)) out.panel_picture.reset();
    }
    if (!out.panel_picture && ports_.log) ports_.log("panel: no picture, so it stays shut: " + error);
    out.ray_strip = render::RayStrip::Create(device_.Get(), static_cast<DXGI_FORMAT>(out.session->plan().color_format), error);

    out.monitor = std::make_unique<render::PanelUi>();
    out.monitor_picture = render::PanelPicture::Create(device_.Get(), queue,
        static_cast<DXGI_FORMAT>(out.session->plan().color_format), out.monitor->context(), error);
    if (out.monitor_picture) {
        for (const auto state : {core::StaminaState::Cold, core::StaminaState::Heat, core::StaminaState::Water,
                                 core::StaminaState::Unknown}) {
            out.monitor->WristMonitor({100, 23, 89, 67, state}, true);
            out.monitor->WristMonitor({45, 67, 89, 90, state}, true, 4, {50, true}, {23, core::SuitBattery::Light::Red});
            if (!out.monitor_picture->Warm(out.monitor->draw_data(), error)) {
                out.monitor_picture.reset();
                break;
            }
        }
        out.monitor->WristTouch();
        if (out.monitor_picture && !out.monitor_picture->Warm(out.monitor->draw_data(), error)) out.monitor_picture.reset();
    }
    if (!out.monitor_picture && ports_.log) ports_.log("wrist: no monitor picture: " + error);
    if (!out.ammo.Open(device_.Get(), queue, static_cast<DXGI_FORMAT>(out.session->plan().color_format), error) && ports_.log)
        ports_.log("wrist: no picture for the rounds: " + error);
    if (!out.photo_card.Open(device_.Get(), error) && ports_.log) ports_.log("photo: none at the wrist: " + error);
}

// The game draws at the size the headset's eyes make, whatever the desktop, and the session opens once its pictures have that
// size. Opening for the desktop's pictures and then again costs memory and time: with frame generation, the pairs of a session
// opened a second time in a game came at 15 a second, not 36. A picture that comes later changes size with the session open, and
// Frame opens it again. Not under the report's lock: the game may take a while, and vr status must still answer.
void VrSession::EnlargePicture() {
    const auto& views = output_->runtime->views().views;
    const auto wanted = core::PictureForEyes(std::max(views[0].recommendedImageRectWidth, views[1].recommendedImageRectWidth),
                                             std::max(views[0].recommendedImageRectHeight, views[1].recommendedImageRectHeight),
                                             SessionBlocks(frame_generation_ || fsr::Player()));
    if (!wanted.width || !AskRenderSize(wanted)) return;
    for (const auto until = GetTickCount64() + 2000; !stop_ && GetTickCount64() < until; Sleep(5)) {
        const auto newest = ring_.load()->Newest();
        if (newest && newest->width == wanted.width && newest->height == wanted.height) return;
    }
}

bool VrSession::Open(std::string& error) {
    auto& out = *output_;
    const auto permit = ports_.ask("simulator");
    if (!Has(permit, "\"ok\": true")) {
        error = core::JsonString(permit, "why");
        return false;
    }
    out.for_player = Has(permit, "\"player\": true");
    if (Has(permit, "\"drew_pairs\": true")) soon_ = true;
    wchar_t option[2]{};
    const bool track = GetEnvironmentVariableW(L"DS2VR_OFXR_TRACKING", option, 2) == 1 && option[0] == L'1';
    // Explicit layers are for the isolated simulator bench. A player's OFXR setup is
    // external and is loaded by OpenXR as an implicit layer, if the user enabled it.
    const bool headset = Has(permit, "\"headset\": true");
    const bool allow_bridge = !out.for_player && !headset;
    if (!xr::UseRuntime(core::JsonString(permit, "manifest"), error) ||
        !(out.runtime = xr::Runtime::Open("ds2vr", error, headset ? nullptr : "xr-sim", track, allow_bridge))) return false;
    // After the instance, when a frame-generation layer the loader brought in is among this process's modules. Once for each
    // start: a session that opens again for a picture of another size keeps the answer and does not walk the modules again.
    if (!frame_generation_known_) {
        frame_generation_ = xr::IsFrameGenerationLayerLoaded();
        // The Dev launcher can request economy for a real 72 Hz runtime. Keep a live
        // change across a resize and leave the Player's saved preference alone.
        if (!out.for_player && GetEnvironmentVariableW(L"DS2VR_TRIPLE_72", option, 2) == 1)
            core::TripleAt72(own_frames_ && !frame_generation_ && option[0] == L'1');
        frame_generation_known_ = true;
    }
    const bool half = GetEnvironmentVariableW(L"DS2VR_HALF_RATE", option, 2) == 1 && option[0] == L'1';
    // Two makers of frames would undo each other's work. The one that runs outside the mod stays.
    if (own_frames_ && frame_generation_) {
        own_frames_ = false;
        if (ports_.log) ports_.log("VR: a frame generator is loaded, so the mod makes no frames of its own");
    }
    if (out.for_player && !fsr::BeginPlayer(device_.Get(), out.runtime->adapter(), error)) return false;
    out.own_blamed = own_frames_;
    if (own_frames_ && !(out.own = OwnFrames::Open(device_.Get(), own_counts_, ports_.log, error))) return false;
    auto* const queue = out.own ? out.own->queue() : queue_.Get();
    if (out.own && ports_.log) ports_.log("VR: the mod makes the frames between two pairs");
    GamePairClock().Start(half || out.own, frame_generation_, out.own != nullptr);
    WantReflex(out.own || frame_generation_);
    UseOwnRenderScale(out.own != nullptr);
    ofxr_clock_ = frame_generation_ && out.runtime->clock();
    EnlargePicture();
    // Each eye is half of the game's picture: images of that size take it pixel for pixel, with nothing resampled, and
    // frame generation finds the game's motion vectors where its pixels are.
    const auto first = ring_.load()->Newest();
    const std::pair<std::uint32_t, std::uint32_t> eye{first ? first->width / 2 : 0, first ? first->height : 0};
    opened_for_ = {first ? first->width : 0, first ? first->height : 0};
    // Its own frames get images with more pixels than the picture, for the dense middle of each eye. Without room for them: as they were.
    const bool middle = !fsr::Player() && out.own && OwnFrames::MiddleAsked();
    std::string no_middle = out.own && !middle ? "left out" : "";
    for (float density = middle ? render::DenseEyes::kDensity : 1;; density = 1) {
        if (!(out.session = xr::Session::Open(*out.runtime, device_.Get(), queue, error, eye.first, eye.second, out.own != nullptr, density))) return false;
        const auto& plan = out.session->plan();
        if (!plan.image_width || (out.dense = render::DenseEyes::Create(device_.Get(), static_cast<DXGI_FORMAT>(plan.color_format), plan.eye_width + 2 * plan.border_x,
                                                                        plan.eye_height + 2 * plan.border_y, plan.border_x, plan.border_y, error))) break;
        no_middle = std::exchange(error, {});
        if (ports_.log) ports_.log("VR: the middle of each eye stays as it was: " + no_middle);
        out.session.reset();
    }
    GamePairGuides().WantMiddle(out.dense != nullptr, no_middle);
    if (!(out.gpu = render::GpuWork::Create(device_.Get(), queue, error)) ||
        !(out.touch = xr::TouchInput::Open(xr::LoaderInputApi(), out.runtime->instance(), out.session->handle(),
                                           out.session->space(), error))) return false;
    for (auto& overlay : out.overlays) overlay.can_draw = [gpu = out.gpu.get()] { return gpu->overlay_available(); };
    const auto& plan = out.session->plan();
    out.blit = render::SbsBlit::Create(device_.Get(), static_cast<DXGI_FORMAT>(plan.color_format), plan.eye_width, plan.eye_height, error);
    if (out.dense && ports_.log) ports_.log("VR: the headset's images are " + std::to_string(plan.image_width) + " x " + std::to_string(plan.image_height) + " for each eye");
    out.backdrop.Open(device_.Get(), plan.color_format, *out.gpu, [this] { turn_image_.Backdrop(); });
    record_.Open(device_.Get(), queue, plan, ports_.log);  // the queue that draws what it copies
    // Without it the headset still shows the world, only no subtitles and no wrist.
    out.hud_blit_made = std::async(std::launch::async, [device = device_, format = static_cast<DXGI_FORMAT>(plan.color_format)] {
        std::string ignored;
        return render::RegionBlit::Create(device.Get(), format, ignored);
    });
    out.body = std::make_unique<xr::BodyFeed>([this](const std::string& request) {
        if (output_->exiting) return std::string(R"({"ok": false})");
        // The frame's own controllers were asked before this, with no hand of his in it.
        if (output_->body && output_->body->uses_offer() && request.starts_with("pad xr sample")) output_->NoteEntryPress(true);
        if (request == "viewpoint on" && (!output_->exploring || !ports_.exploring())) return std::string(R"({"ok": false})");
        return ports_.ask(request);
    });
    OpenPanel();
    const auto card = device_->GetAdapterLuid();
    const auto parts = std::make_shared<CardPartsReader>(std::array{CardWorkReader(card), CardWorkReader(card, WorkOf::Game), CardWorkReader(card, WorkOf::Paging)}, QpcSeconds);
    memory_.Start(CardMemoryReader(card, true), ports_.log, [this] { return rate_.load(); }, std::chrono::seconds(1), [parts] { return parts->Read(); },
                  [card] { return LineOf(ReadCardPrograms(card)); });
    if (out.own) {  // after the panel, which gives the eyes the player's. Its rule stands still while the game draws both eyes
        shares_.Start({CardWorkReader(device_->GetAdapterLuid()),
                       [this]() -> ShareWatch::Pairs {
                           const std::int64_t refresh = display_period_ns_;
                           const auto last = GamePairLoad().Last();
                           return {!GameEyes().OnScreen() && GameEyes().Showing(GetTickCount64()) == Drawn::Pair, last.since, 1e-9 * static_cast<double>(refresh) * core::RefreshesPerPair(refresh),
                                   last.number, one_eye::Alone()};
                       },
                       [] { return !EyeScaleHeld(); }, EyeScaleOfBoth, [] { return one_eye::MostShare(MostEyeScale(EyeScaleOfBoth()), EyeScaleOfBoth()); }, FindEyeScale, QpcSeconds, ports_.log, one_eye::Leaps});
    }
    {
        const std::lock_guard lock(report_);
        eye_width_ = plan.eye_width;
        eye_height_ = plan.eye_height;
        headset_width_ = plan.headset_width;
        headset_height_ = plan.headset_height;
    }
    return static_cast<bool>(out.blit);
}
