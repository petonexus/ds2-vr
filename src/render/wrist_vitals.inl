// Part of panel_ui.cpp. Three independent gauges use the left side of the existing watch header.
void DrawVitals(ImDrawList* list, ImFont* font, core::Vitals values, core::UiLanguage language) {
    constexpr float width = 150, step = 161;
    const auto draw = [&](int cell, const char* name, unsigned value, ImU32 ink) {
        if (value > 100) return;
        const float x = 22 + cell * step;
        const auto text = std::to_string(value) + "%";
        const float right = x + width - Measure(font, kRegularSize, text).x;
        Put(list, font, kRegularSize, {x, 10}, kText, name);
        Put(list, font, kRegularSize, {right, 10}, kText, text);
        list->AddRectFilled({x, 52}, {x + width, 63}, kCyanFaint);
        if (value) list->AddRectFilled({x, 52}, {x + width * value / 100, 63}, ink);
        if (cell == 1 && values.ceiling >= value && values.ceiling < 100) {
            const float at = x + width * values.ceiling / 100;
            list->AddRectFilled({at - 1, 49}, {at + 1, 66}, kText);
        }
    };
    draw(0, core::UiText(language, "Blood", "Sangue"), values.blood, IM_COL32(245, 126, 130, 255));
    draw(1, core::UiText(language, "Stamina", "Resistência"), values.stamina, kCyan);
    draw(2, core::UiText(language, "Breath", "Fôlego"), values.breath, kText);
}

void WatchMenu(ImDrawList* list, ImFont* medium, ImFont* regular, core::StaminaState state, core::UiLanguage language) {
    if (!regular) {
        list->AddRect({510, 18}, {kGuideWidth - 26, 66}, kCyanLine, 4.0f, kLine);
        list->AddText(medium, kMediumSize, {538, 22}, kCyan, "MENU");
        return;
    }
    // An environmental warning takes the place of the map hint, never the button name.
    const char* condition = core::UiText(language, "MAP", "MAPA");
    auto ink = kCyan;
    switch (state) {
        case core::StaminaState::Cold: condition = core::UiText(language, "COLD", "FRIO"); break;
        case core::StaminaState::Water: condition = core::UiText(language, "WATER", "ÁGUA"); break;
        case core::StaminaState::Heat: condition = core::UiText(language, "HEAT", "CALOR"); ink = IM_COL32(255, 148, 85, 255); break;
        default: break;
    }
    const float x = 578 - Measure(regular, kRegularSize, condition).x * .5f;
    Put(list, regular, kRegularSize, {x, 4}, ink, condition);
    list->AddRect({520, 41}, {636, 79}, kCyanLine, 4.f, kLine);
    Put(list, regular, kRegularSize, {578 - Measure(regular, kRegularSize, "MENU").x * .5f, 43}, kText, "MENU");
}
