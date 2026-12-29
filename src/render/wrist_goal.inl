// Map text remains separate from the original HUD crop and uses the existing guide layer.
bool PanelUi::ReadGoal(std::string_view text, core::Vitals levels) {
    State::Layout layout{State::StaticView::Goal};
    if (text.empty() || text.size() >= layout.goal.size()) return false;
    layout.levels = levels;
    std::copy(text.begin(), text.end(), layout.goal.begin());
    state_->Passive([&](ImDrawList* list) {
        state_->goal_fits = false;
        auto* font = state_->regular;
        for (const char *p = text.data(), *end = p + text.size(); p < end;) {
            unsigned rune{};
            const int size = ImTextCharFromUtf8(&rune, p, end);
            if (size <= 0 || rune < 32 || rune > IM_UNICODE_CODEPOINT_MAX || rune == IM_UNICODE_CODEPOINT_INVALID ||
                !font->IsGlyphInFont(static_cast<ImWchar>(rune))) return;
            p += size;
        }
        constexpr float width = kGuideWidth - 64;
        for (const float size : {34.f, 30.f, 28.f}) {
            const auto measured = Measure(font, size, text, width);
            if (measured.x > width + 1 || measured.y > kGoalHeight - 140) continue;
            state_->Guide(list, false, false, levels);
            list->AddRectFilled({2, kGuideBar - 2}, {kGuideWidth - 2, kGoalHeight - 2}, kGlass);
            list->AddRectFilled({2, kGuideBar - 2}, {7, kGoalHeight - 2}, kCyan);
            Put(list, state_->medium, 30, {32, 89}, kCyan, state_->T("MAIN GOAL", "OBJETIVO PRINCIPAL"));
            Put(list, font, 28, {400, 90}, kTextDim, state_->T("Stick right for HUD grid", "À direita: grade do HUD"));
            Put(list, font, size, {32, 128}, kText, text, width);
            state_->goal_fits = true;
            break;
        }
    }, layout);
    return state_->goal_fits;
}

static void HudLocator(ImDrawList* list, ImVec2 start, ImVec2 size, unsigned tile) {
    list->AddRect(start, start + size, kCyanLine, 0, kLine);
    const auto crop = core::WristReader::Crop(1000, 1000, tile);
    const ImVec2 top = start + ImVec2(size.x * crop.left, size.y * crop.top) * .001f;
    list->AddRectFilled(top, top + ImVec2(size.x * crop.width, size.y * crop.height) * .001f, kCyan);
}

void PanelUi::ReadHud(unsigned tile, bool content, bool extend, bool waiting, bool unstable, core::Vitals levels) {
    state_->Passive([&](ImDrawList* list) {
        state_->Guide(list, false, unstable, levels);
        list->AddRectFilled({2, kGuideBar - 2}, {kGuideWidth - 2, kGuideHeight - 2}, kGlass);
        list->AddRectFilled({2, kGuideBar - 2}, {7, kGuideHeight - 2}, kCyan);
        if (!tile) {
            Put(list, state_->regular, kRegularSize, {32, 92}, kText,
                extend ? state_->T("Hold your watch farther out", "Afaste o pulso") :
                         state_->T("Pull watch 7 cm closer to read the HUD", "Aproxime o pulso 7 cm para ver o HUD"));
            Put(list, state_->regular, kRegularSize, {32, 129}, kTextDim,
                state_->T("Right stick left for goal, up for gear", "Analógico direito: esquerda, objetivo. Cima, equipamento."));
            return;
        }
        // The cyan window is the position of this crop on the game's interface.
        HudLocator(list, {32, 96}, {108, 66}, tile);
        const bool objective = tile == core::WristReader::kObjectives;
        const char* area = objective ? state_->T("Upper-left game HUD", "HUD superior esquerdo") : state_->T("Game HUD", "HUD do jogo");
        const char* empty = objective ? state_->T("No objective text captured", "Objetivo indisponível") : state_->T("No detail here", "Sem detalhes");
        const char* title = waiting ? state_->T("Waiting for HUD", "Aguardando o HUD") : content ? area : empty;
        Put(list, state_->regular, kRegularSize, {166, 92}, kText, title);
        Put(list, state_->regular, kRegularSize, {166, 129}, kTextDim,
            objective ? state_->T("Stick right for HUD grid", "À direita: grade do HUD") :
                        state_->T("Move to inspect. Extend to return.", "Mova o pulso. Afaste para voltar."));
    }, {State::StaticView::Reader, tile, content, extend, {}, waiting, unstable, levels});
}
