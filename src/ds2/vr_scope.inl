// The head between two pairs, for a frame generator, in the scope's field while one is open.
void VrSession::RefreshHead() {
    auto& out = *output_;
    if (!ofxr_clock_ || stop_ || !out.gap.Due(GetTickCount64()) || !lens_ || panel_open_ ||
        !out.body->head_taken() || !out.exploring || !ports_.exploring()) return;
    ++ofxr_head_checks_;
    const auto fresh = out.session->FreshHead();
    if (!fresh) return;
    const auto lens = out.scope.Drawn(*fresh, *lens_);
    if (lens.from) RecordEyeLens(fresh->view_serial, lens);  // before the camera's thread can see this serial
    if (!out.body->RefreshHead(*fresh)) return;
    ++ofxr_heads_;
    out.Remember(*fresh, lens, false);
}
