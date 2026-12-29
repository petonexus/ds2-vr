// What stands on the watch while a menu, the map or a scene is on the flat screen. Read at 40 cm, 8 cm across.
void PanelUi::WristTouch() {
    state_->Passive([&](ImDrawList* list) {
        auto* medium = state_->medium;
        WristGlass(list, {kTouchWidth, kTouchHeight});
        const auto line = [&](float y, float size, ImU32 ink, const char* text) {
            Put(list, medium, size, {(kTouchWidth - Measure(medium, size, text).x) / 2, y}, ink, text);
        };
        line(6, 46, kText, state_->T("Touch here", "Toque aqui"));
        line(58, 32, kCyan, state_->T("View button", "Botão View"));
    }, {State::StaticView::Touch});
}
