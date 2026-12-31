// The session loop, game exit observation and ordered shutdown. Included after Output.

VrSession::VrSession(VrPorts ports) : ports_(std::move(ports)) {}

bool VrSession::Stop(std::uint64_t limit_ms) {
    stop_ = true;
    on_ = false;
    const auto until = GetTickCount64() + limit_ms;
    while (!done_) {
        if (GetTickCount64() >= until) return false;
        Sleep(2);
    }
    if (thread_.joinable()) thread_.join();
    return true;
}

VrSession::~VrSession() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    Close();
}

void VrSession::Run() {
    std::string error;
    bool again = true;
    while (again) {
        stereo_watch_.Pause();
        first_pair_.Pause();
        output_ = std::make_unique<Output>();
        own_trial_.Open();
        while ((!ring_.load() || !ring_.load()->Newest()) && !stop_) Sleep(5);
        if (!stop_ && Open(error)) {
            while (!stop_) {
                const auto now = GetTickCount64();
                // In a native menu the world and camera have already been returned.
                // A committed game exit can stop the producer before its next Present.
                if (state_ == State::Screen && !output_->exploring && ports_.exiting && ports_.exiting()) {
                    output_->exiting = true;
                    on_ = false;
                    stop_ = true;
                    if (ports_.log) ports_.log("VR: game loop exit posted on screen, releasing XR");
                    break;
                }
                if (!Permitted(now, error) || !Frame(error)) break;
                Lead(now);
            }
        }
        // A session that fails while the mod makes frames of its own opens again: the player keeps the headset. With them, unless they
        // fail twice in a row before they have worked for some seconds. The runner and the headset itself still have the last word.
        const bool anew = output_->own_blamed && !error.empty() && !stop_ && own_frames_;
        if (anew) {
            const bool with = own_trial_.Again(GetTickCount64());
            if (!with) {
                own_frames_ = false;
                const std::lock_guard lock(report_);
                own_off_ = error;
            }
            if (ports_.log) ports_.log(std::string("VR: opening again ") + (with ? "with" : "without") + " the mod's own frames, after: " + error);
            error.clear();
        }
        // A picture that changed size ends the session only to open it again, for eyes of the new size.
        again = (resized_ || anew) && !stop_ && error.empty();
        resized_ = false;
        const bool failed = !error.empty() && !stop_;
        Say(again ? State::Waiting : State::Stopping, error);
        const bool exiting = output_->exiting;
        if (!exiting) {
            ports_.ask("view pair off");
            if (output_->body) output_->body->End();
            ports_.ask("viewpoint off");
            // The renderer returns to its own profile within a few frames.
            const auto until = GetTickCount64() + 1000;
            while (GetTickCount64() < until && Has(ports_.ask("view pair"), "\"restoring\": true")) Sleep(5);
        }
        Close();
        if (!again) {
            stop_ = true;
            const bool released = ReleasePictures();
            GiveBackRenderSize(exiting);
            if (exiting && ports_.log) ports_.log(released ? "VR: pictures released" : "VR: pictures still owned");
            Say(failed ? State::Failed : State::Off, error);
        }
    }
}

// The session ends as the runtime wants it, unless the runtime takes too long. Nothing goes before the GPU is done.
void VrSession::Close() {
    AimRideMark(false, 0);
    AimCompassMark(false, 0);
    NoteRestHead(nullptr, 0);
    GamePairClock().Stop();
    CancelCardSample();
    GiveBackReflex();  // a game that ends is in a menu, where it does not rest: nothing is said to a driver that goes away
    shares_.Stop();
    memory_.Stop();
    if (!output_) return;
    ports_.lens({});
    auto& out = *output_;
    if (ports_.gear) ports_.gear(core::GearAction::Cancel, 0, GetTickCount64());
    if (out.touch) out.vibrator.Stop(*out.touch);
    if (out.session) {
        out.session->RequestExit();
        std::string error;
        for (const auto until = GetTickCount64() + 1500; GetTickCount64() < until && out.session->Poll(error);) {
            if (!out.session->running()) Sleep(1);
            else if (!out.session->RunFrame([](const xr::StereoFrame&) { return false; }, error)) break;
        }
    }
    if (out.gpu) out.gpu->Wait();
    record_.Close(); out.photo.Close();
    if (out.exiting && ports_.log) ports_.log("VR: XR exit requested and GPU drained");
    {
        const std::lock_guard lock(panel_lock_);
        panel_ = nullptr;
    }
    panel_open_ = false;
    out.body.reset();
    out.touch.reset();
    out.session.reset();
    out.runtime.reset();
    if (out.exiting && ports_.log) ports_.log("VR: XR objects released");
    // Last, so the headset is let go before the panel's writer finishes on a slow disk. The picture goes before the panel: it
    // draws in the panel's context.
    out.panel_picture.reset();
    out.panel.reset();
    output_.reset();
    if (asked_.valid()) asked_.wait();  // it runs in this version of the mod
    const std::lock_guard lock(report_);
    lens_.reset();
    first_person_ = false;
}
