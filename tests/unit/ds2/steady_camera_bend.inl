void AClippedFootCameraSharesThePhysicalDescent() {
    using ds2::CameraPosture;
    constexpr double standing = 1.8181, crouched = 1.3098;
    const auto body = Body(100, 55, 128.4559);
    for (const double travel : {0., .4, 1.}) {
        ds2::SteadyCamera steady;
        double now = 1;
        const auto walk = [&](double level, bool low, float room = -1.10f) {
            auto game = Camera(100, 55, 128.4559 + level, 65, low ? 75.f : 0.f);
            auto head = Head(0, low ? -75.f : 0.f);
            if (low) {
                head.position = {0, room, -.50f};
                for (std::size_t i = 0; i < 3; ++i) game.position[i] = std::lerp(body.position[i] +
                    (i == 2 ? level : 0), game.position[i], travel);
            }
            const auto view = steady.Follow(game, body, head, 0, true, now += kFrame, 7, CameraPosture::OnFoot);
            return decima::TrackHead(view, head)->position[2] - body.position[2];
        };
        double reference = 0;
        for (int i = 0; i < 100; ++i) reference = walk(standing, false);
        for (int i = 0; i < 8; ++i) walk(standing, true);
        double lowest = 0;
        for (int i = 0; i < 100; ++i) lowest = walk(crouched, true);
        Check(Near(reference - lowest, 1.10, .01), "a clipped on-foot camera adds the room descent only once");
        Check(steady.crouched(now) == true, "the clipped native camera still provides current crouch feedback");
        for (int i = 0; i < 100; ++i) lowest = walk(standing, false);
        Check(Near(lowest, reference, .01), "the clipped bend returns to the same measured standing height");
        for (int i = 0; i < 100; ++i) lowest = walk(crouched, true, 0);
        Check(Near(lowest, crouched, .02), "a native crouch with a neutral tracked height still lowers the view");
        Check(Near(walk(crouched, true, -.4f), lowest - .4, .01),
              "an additional lean above an established native crouch keeps its physical travel");
    }
    ds2::SteadyCamera steady;
    const auto head = Head(0, -75);
    auto away = Camera(100, 58, 130, 65, 75);
    Check(steady.Follow(away, body, head, 0, true, 1, 7, CameraPosture::OnFoot).position == away.position,
          "a far view cannot enter the clipped camera path");
    auto unsteered = Camera(100, 55, 130, 65, 75);
    unsteered.position = {100, 55, 130};
    Check(steady.Follow(unsteered, body, head, 0, false, 1.01, 7, CameraPosture::OnFoot).position == unsteered.position,
          "a camera without active steering keeps the original fallback");
}
