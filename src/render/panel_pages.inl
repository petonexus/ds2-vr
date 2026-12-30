// The pages of the panel, inside PanelUi::State: the title and the tabs, the page itself and a line that says what each button does.
void Draw(const PanelView& view) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight));
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("panel", nullptr, flags)) {
        if (OnStrip(view)) Strip(view);
        else {
            Pane(ImGui::GetWindowDrawList(), ImVec2(0, 0), ImVec2(kWidth, kHeight));
            Header(view);
            Content(view);
            Footer(view);
        }
    }
    ImGui::End();
    Pointer();
}

void Header(const PanelView& view) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    Spaced(list, light, kKickerSize, ImVec2(kTitleX, kKickerY), kTextDim, "DEATH STRANDING 2 VR");
    if (!view.dev_rates.empty()) {
        const float right = kWidth - kMargin;
        const float width = Measure(regular, kRegularSize, view.dev_rates).x;
        Put(list, regular, kRegularSize, {right - width, 4}, kCyan, view.dev_rates);
    }
    Neon(list, ImVec2(kTitleX, kTitleY), kTitleSize, T("VR TERMINAL", "TERMINAL VR"));
    Dots(list, ImVec2(kTitleX, kHeaderHeight - kLine));
    list->AddRectFilled(ImVec2(kTitleX, kHeaderHeight - kLine), ImVec2(kWidth - kMargin, kHeaderHeight), kHair);

    struct Tab {
        PanelTab tab;
        const char* name;
        const char* label;
        const char* portuguese;
    };
    static constexpr Tab kTabs[] = {{PanelTab::Settings, "tab.settings", "SETTINGS", "AJUSTES"},
                                    {PanelTab::Run, "tab.run", "THIS RUN", "SESSÃO"},
                                    {PanelTab::Controls, "tab.controls", "CONTROLS", "CONTROLES"},
                                    {PanelTab::Guide, "tab.guide", "GUIDE", "GUIA"}};
    const auto tabs = Tabs(view);
    // From the right: the close button, the plate of the right grip, the tabs and the plate of the left grip.
    const float close_x = kWidth - kMargin - kCloseSize;
    float width[std::size(kTabs)], all = 0;
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const auto& each = kTabs[static_cast<std::size_t>(tabs[i])];
        all += width[i] = Spaced(nullptr, regular, kRegularSize, {}, 0, T(each.label, each.portuguese)) + 2 * kTabPad;
    }
    const float plate_y = kTabTop + (kTabHeight - kPlateHeight) / 2;
    const char* previous_tab = controls.Simple() ? "GRIP" : Cap(Slot::GripLeft);
    const char* next_tab = controls.Simple() ? "GRIP" : Cap(Slot::GripRight);
    const float plate = PlateWidth(medium, kPlateSize, kPlateHeight, next_tab);
    float x = close_x - 2 * kButtonGap - plate - kButtonGap / 2 - all;
    const float before = PlateWidth(medium, kPlateSize, kPlateHeight, previous_tab);
    Plate(list, medium, kPlateSize, ImVec2(x - kButtonGap / 2 - before, plate_y), kPlateHeight, previous_tab);
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const auto& each = kTabs[static_cast<std::size_t>(tabs[i])];
        const ImVec2 at(x, kTabTop), end(x + width[i], kTabTop + kTabHeight);
        const Hit hit = Item(each.name, at, end - at);
        if (hit.pressed) Select(each.tab);
        const bool shown = tab == each.tab;
        if (shown) Chosen(list, at, end, kCyan);
        else {
            if (hit.lit) Lit(list, at, end);
            else list->AddRectFilled({at.x + 3, end.y - 2}, {end.x - 3, end.y}, kHair);
        }
        Spaced(list, regular, kRegularSize, ImVec2(x + kTabPad, kTabTop + (kTabHeight - kRegularSize) / 2), shown || hit.lit ? kText : kTextDim,
               T(each.label, each.portuguese));
        x += width[i];
    }
    Plate(list, medium, kPlateSize, ImVec2(x + kButtonGap / 2, plate_y), kPlateHeight, next_tab);
    if (Button("close", ImVec2(close_x, kTabTop - 2), ImVec2(kCloseSize, kCloseSize), Glyph::Cross, {})) actions.push_back({PanelAction::Kind::Close, 0, 0});
}

// What each button of the controllers does here, as the game's menus say it at their foot.
void Footer(const PanelView& view) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float top = kHeight - kFooterHeight;
    list->AddRectFilled(ImVec2(kMargin, top), ImVec2(kWidth - kMargin, top + kRule), kHair);
    const float y = top + (kFooterHeight - kPlateHeight) / 2 - 4;
    const std::pair<const char*, const char*> hints[] = {
        {controls.Simple() ? T("TRIGGER", "GATILHO") : Cap(Slot::Fire), T("choose", "escolher")},
        {controls.Simple() ? T("STICK", "ANALÓGICO") : Name(Slot::Turn), tab == PanelTab::Controls || tab == PanelTab::Guide ? T("scroll", "rolar") : T("move", "mover")},
        {Cap(Slot::Back), T("close", "fechar")},
    };
    float x = kMargin;
    for (const auto& [button, does] : hints) {
        x += Plate(list, medium, kPlateSize, ImVec2(x, y), kPlateHeight, button) + 10;
        Put(list, light, kLightSize, ImVec2(x, y + (kPlateHeight - kLightSize) / 2), kText, does);
        x += Measure(light, kLightSize, does).x + 28;
    }
    if (tab == PanelTab::Guide) {
        const bool off = view.wheel_tutorial < 0;
        const auto label = off ? T("Tutorial off in Comfort", "Tutorial desligado em Conforto") :
                                 T("Wheel tutorial", "Tutorial da roda");
        constexpr float end = kWidth - kMargin, wide = 160;
        const float right = off ? end : end - 2 * (wide + kButtonGap);
        Put(list, light, kLightSize, {right - Measure(light, kLightSize, label).x, y + (kPlateHeight - kLightSize) / 2}, kText, label);
        if (off) return;
        if (Button("wheel.skip", {right + kButtonGap, top + 6}, {wide, 48}, Glyph::Text, T("Skip", "Pular"), false, view.wheel_tutorial < core::WheelTutorial::kDone))
            actions.push_back({PanelAction::Kind::SkipWheel});
        if (Button("wheel.replay", {end - wide, top + 6}, {wide, 48}, Glyph::Text, T("Replay", "Repetir"), false, view.wheel_tutorial > 0))
            actions.push_back({PanelAction::Kind::ReplayWheel});
    }
    if (tab == PanelTab::Run && !view.rehearsals.empty()) {
        constexpr float wide = 270, high = 48;
        const auto* label = choosing_rehearsal ? T("Back to checks", "Voltar às marcas") : T("Rehearsals", "Roteiros");
        if (Button("rehearsals.toggle", {kWidth - kMargin - wide, top + 6}, {wide, high}, Glyph::Text, label)) {
            choosing_rehearsal = !choosing_rehearsal;
            fresh = true;
        }
    }
}

void Content(const PanelView& view) {
    const bool rail = tab == PanelTab::Settings && !view.groups.empty();
    const ImVec2 at(rail ? kMargin + kRailWidth + kRailGap : kMargin, kHeaderHeight + kContentGap);
    if (group >= view.groups.size()) group = 0;
    ImGui::SetCursorScreenPos(at);
    settling = settles > 0;
    focus_first = std::exchange(fresh, false) || settles == 1;
    if (settling) --settles, ImGui::SetNextWindowScroll(ImVec2(0, scroll));
    else if (focus_first || std::exchange(from_top, false)) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    if (ImGui::BeginChild("list", ImVec2(kWidth - kMargin - at.x, kHeight - kFooterHeight - at.y), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground)) {
        in_list = true;
        switch (tab) {
        case PanelTab::Settings: Settings(view); break;
        case PanelTab::Run: Run(view); break;
        case PanelTab::Controls: Controls(view.controls); break;
        case PanelTab::Guide: Controls(view.guide); break;
        }
        // A tab with nothing to focus is scrolled by the stick.
        if (!Focusable(view) && std::abs(stick_y) > kStickOff)
            ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - stick_y * kScrollSpeed * seconds, 0.0f, ImGui::GetScrollMaxY()));
        if (!settling) scroll = ImGui::GetScrollY();
        in_list = false;
    }
    ImGui::EndChild();
    focus_first = settling = false;
    if (rail) Rail(view, ImVec2(kMargin, at.y));
}

// The groups, and below them the one thing a player reaches for most: standing in the middle again.
void Rail(const PanelView& view, ImVec2 at) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float foot = kHeight - kFooterHeight - kContentGap;
    list->AddRectFilled({at.x + kRailWidth + kRailGap / 2, at.y}, {at.x + kRailWidth + kRailGap / 2 + kRule, foot}, kHair);
    in_list = true;
    const float high = view.groups.size() > 5 ? kGroupLow : kGroupHeight;  // six leave less room each over the button at the foot
    for (std::size_t i = 0; i < view.groups.size(); ++i) {
        const ImVec2 lo = at + ImVec2(0, static_cast<float>(i) * (high + kGroupGap)), hi = lo + ImVec2(kRailWidth, high);
        const Hit hit = Item("group." + std::to_string(i), lo, hi - lo);
        if (hit.pressed && group != i) {
            group = i;
            from_top = true;
        }
        // The stick goes sideways only to what stands beside it, and no row of the forms stands beside their name: the focus goes there.
        if (hit.pressed && i == view.compare.group && !view.compare.forms.empty()) fresh = true;
        const bool on = group == i;
        if (on) Chosen(list, lo, hi, kCyan);
        else if (hit.lit || hit.held) Lit(list, lo, hi, hit.held);
        const ImU32 ink = on || hit.lit ? kText : kTextDim;
        GroupSign(list, view.groups[i].sign, {lo.x + 40, (lo.y + hi.y) / 2}, ink);
        constexpr float kRoom = kRailWidth - 84;
        const bool small = Measure(regular, kRegularSize, view.groups[i].name).x > kRoom;  // a long name in small letters, and not cut
        auto* const font = small ? light : regular;
        const float size = small ? kLightSize : kRegularSize;
        Put(list, font, size, {lo.x + 76, lo.y + (high - size) / 2 - 1}, ink, FitPlain(font, size, view.groups[i].name, kRoom));
    }
    if (view.can_recenter) {
        const float note = 2 * kLightSize + 8;
        if (Button("recenter", {at.x, foot - note - kRecenterHeight}, {kRailWidth, kRecenterHeight}, Glyph::Text, T("Recenter", "Centralizar")))
            actions.push_back({PanelAction::Kind::Recenter});
        const std::string_view says = view.recenter_note.empty() ? T("Stands you in the middle again", "Alinha a vista com o seu corpo") : std::string_view(view.recenter_note);
        Put(list, light, kLightSize, {at.x + 2, foot - note + 8}, view.recenter_note.empty() ? kTextDim : kCyan, says, kRailWidth);
    }
    in_list = false;
}

// Whether a row is the one in hand: under the pointer, or with the focus of the stick on one of its buttons.
bool InHand(ImVec2 lo, ImVec2 hi, std::size_t row) const {
    if (pointer) return ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImRect(lo, hi).Contains(*pointer);
    return focused_row == row + 1 && ImGui::GetIO().NavVisible;
}

// What a row of the settings is, and below it in small what it does. `words` is how wide that may be.
void RowWords(ImDrawList* list, ImVec2 at, float words, std::string_view label, std::string_view hint) {
    const float text_y = at.y + (hint.empty() ? (kSettingRow - kMediumSize) / 2 : 12);
    Put(list, medium, kMediumSize, {at.x + kInset, text_y}, kText, FitPlain(medium, kMediumSize, label, words));
    Put(list, light, kLightSize, {at.x + kInset, text_y + kMediumSize + 2}, kTextDim,
        Fit(hint, 2 * kLightSize + 1, [&](std::string_view s) { return Measure(light, kLightSize, s, words).y; }), words);
}

void Settings(const PanelView& view) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    std::size_t focused = 0;
    if (view.arms && (view.groups.empty() || group == 1)) {
        const auto& arms = *view.arms;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        constexpr float wide = 184;
        const float x = at.x + width - kInset - 2 * wide - kButtonGap, top = at.y + (kSettingRow - kButtonHeight) / 2;
        RowWords(list, at, x - at.x - kInset - 24, T("Arm reach for balance", "Braços e equilíbrio"), arms.hint);
        if (Button("arms.measure", {x, top}, {wide, kButtonHeight}, Glyph::Text,
                   arms.measuring ? T("Cancel", "Cancelar") : T("Measure", "Medir"), false, arms.can_measure))
            actions.push_back({PanelAction::Kind::MeasureArms});
        if (Button("arms.reset", {x + wide + kButtonGap, top}, {wide, kButtonHeight}, Glyph::Text,
                   T("Default", "Padrão"), false, arms.can_reset))
            actions.push_back({PanelAction::Kind::ResetArms});
        Rule(list, at, width, at.y + kSettingRow, kCyanFaint);
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, kSettingRow));
    }
    for (std::size_t i = 0; i < view.settings.size(); ++i) {
        const PanelSetting& setting = view.settings[i];
        if (!view.groups.empty() && setting.group != group) continue;
        // Readings have no focus target. Fit all five below the FPS switch without scrolling.
        constexpr float reading = 96;
        const float height = setting.read_only ? reading : kSettingRow;
        const ImVec2 at = ImGui::GetCursorScreenPos(), end = at + ImVec2(width, height);
        if (!setting.read_only && InHand(at, end, i)) Lit(list, at + ImVec2(0, 3), end - ImVec2(0, 3));
        const float more_x = end.x - kStepWidth - kInset, less_x = more_x - kValueWidth - kStepWidth;
        if (!setting.read_only) RowWords(list, at, less_x - 24 - (at.x + kInset), setting.label, setting.hint);

        const float top = at.y + (kSettingRow - kButtonHeight) / 2;
        const std::string name = "setting." + std::to_string(i);
        bool less = false, more, reached = false;
        if (setting.read_only) {
            const auto value = FitPlain(medium, kMediumSize, setting.value, end.x - kInset - less_x);
            const auto measured = Measure(medium, kMediumSize, value);
            const ImVec2 start(end.x - kInset - measured.x, at.y + 12);
            const float left = at.x + kInset;
            Put(list, medium, kMediumSize, {left, start.y}, kText, FitPlain(medium, kMediumSize, setting.label, start.x - left - 24));
            Put(list, light, kLightSize, {left, start.y + kMediumSize + 2}, kTextDim,
                FitPlain(light, kLightSize, setting.hint, width - 2 * kInset));
            Put(list, medium, kMediumSize, start, kCyan, value);
            Record(name + ".value", start, start + measured);
            more = false;
        } else if (!setting.on.empty() && setting.off.empty()) {
            more = Button(name + ".more", {less_x, top}, {more_x + kStepWidth - less_x, kButtonHeight}, Glyph::Text, setting.on, false, setting.more);
        } else if (!setting.on.empty()) {
            // Both words are on view and the one that holds is lit, so nobody has to try it to learn what the other one is.
            const ImVec2 half((more_x + kStepWidth - less_x - kLine) / 2, kButtonHeight);
            less = Choice(name + ".less", {less_x, top}, half, setting.off, setting.less);
            reached = ImGui::IsItemFocused();
            more = Choice(name + ".more", {less_x + half.x + kLine, top}, half, setting.on, setting.more);
        } else {
            const std::string value = FitPlain(medium, kMediumSize, setting.value, kValueWidth - 2 * kButtonGap);
            const float value_width = Measure(medium, kMediumSize, value).x, middle = less_x + kStepWidth + kValueWidth / 2;
            const bool bar = setting.share >= 0;
            Put(list, medium, kMediumSize, {middle - value_width / 2, at.y + (kSettingRow - kMediumSize) / 2 - (bar ? 12 : 0)}, kText, value);
            if (bar) Gauge(list, {middle - kGaugeWidth / 2, at.y + kSettingRow / 2 + 18}, kGaugeWidth, 10, setting.share);
            const ImVec2 size(kStepWidth, kButtonHeight);
            less = Button(name + ".less", {less_x, top}, size, Glyph::Minus, {}, false, setting.less);
            reached = ImGui::IsItemFocused();
            more = Button(name + ".more", {more_x, top}, size, Glyph::Plus, {}, false, setting.more);
        }
        if (!setting.read_only && (reached || ImGui::IsItemFocused())) focused = i + 1;
        if (less) actions.push_back({PanelAction::Kind::Less, i, 0});
        if (more) actions.push_back({PanelAction::Kind::More, i, 0});
        Rule(list, at, width, end.y, kCyanFaint);
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, height));
    }
    if (!view.compare.forms.empty() && (view.groups.empty() || group == view.compare.group)) focused = std::max(focused, Forms(view, width));
    focused_row = focused;
}

// One of the two words of a choice. The one that holds cannot be chosen again: it is lit and passed over.
bool Choice(const std::string& name, ImVec2 at, ImVec2 size, std::string_view word, bool other) {
    const Hit hit = Item(name, at, size, other);
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 end = at + size;
    if (!other) Chosen(list, at, end, kCyan);
    else {
        list->AddRectFilled(at, end, kDeep);
        if (hit.lit || hit.held) Lit(list, at, end, hit.held);
        else list->AddRect(at + ImVec2(1, 1), end - ImVec2(1, 1), kCyanLine, 0, kLine);
    }
    const auto fit = FitPlain(regular, kRegularSize, word, size.x - 16);
    Put(list, regular, kRegularSize, at + ImVec2((size.x - Measure(regular, kRegularSize, fit).x) / 2, (size.y - kRegularSize) / 2 - 1),
        !other || hit.lit ? kText : kTextDim, fit);
    return hit.pressed && other;
}

bool Rehearsals(const PanelView& view, float width) {
    if (!choosing_rehearsal || view.rehearsals.empty()) return false;
    constexpr float high = 64;
    for (std::size_t i = 0; i < view.rehearsals.size(); ++i) {
        const auto at = ImGui::GetCursorScreenPos();
        const auto title = FitPlain(medium, kMediumSize, view.rehearsals[i], width - 4 * kInset);
        if (Button("rehearsal." + std::to_string(i), at + ImVec2(kInset, 4), {width - 2 * kInset, high}, Glyph::Text, title, i == view.selected_rehearsal)) {
            actions.push_back({PanelAction::Kind::Rehearsal, i});
            choosing_rehearsal = false;
            fresh = true;
        }
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({width, high + 10});
    }
    return true;
}

// The head of the list: its title, and a tick for each check, so what is left shows at a glance.
void RunHead(const PanelView& view, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const auto lines = Lines(medium, kMediumSize, Upper(view.run_title), width - 2 * kInset);
    float y = at.y + kTitlePad;
    for (const auto& line : lines) {
        Spaced(list, medium, kMediumSize, {at.x + kInset, y + (kTitleLine - kMediumSize) / 2}, kCyan, line);
        y += kTitleLine;
    }
    int ok = 0, bad = 0;
    for (const auto& check : view.checks) (check.mark == 1 ? ok : bad) += check.mark == 1 || check.mark == 2;
    const std::string tally = std::to_string(ok) + " OK   " + std::to_string(bad) + T(" not ok   ", " falhou   ") +
                              std::to_string(static_cast<int>(view.checks.size()) - ok - bad) + T(" open", " sem marca");
    const float tally_width = Measure(light, kLightSize, tally).x;
    const float bar = width - 2 * kInset - tally_width - 24, each = bar / static_cast<float>(view.checks.size());
    for (std::size_t i = 0; i < view.checks.size(); ++i) {
        const int mark = view.checks[i].mark;
        const float x = at.x + kInset + static_cast<float>(i) * each;
        list->AddRectFilled({x, y + 10}, {x + std::max(each - 3, 1.f), y + 24}, mark == 1 ? kTealLine : mark == 2 ? kOrange : kTickOff);
    }
    Put(list, light, kLightSize, {at.x + width - kInset - tally_width, y + 2}, kTextDim, tally);
    y += kLightSize + kTitlePad;
    Rule(list, at, width, y, kHair);
    ImGui::Dummy(ImVec2(width, y - at.y));
}

// Before what to do an arrow, before what should come of it an eye.
void CheckSign(ImDrawList* list, ImVec2 mid, bool result) {
    if (!result) {
        list->AddTriangleFilled(mid + ImVec2(-7, -10), mid + ImVec2(-7, 10), mid + ImVec2(9, 0), kCyan);
        return;
    }
    list->PathLineTo(mid + ImVec2(-13, 0));
    list->PathBezierQuadraticCurveTo(mid + ImVec2(0, -15), mid + ImVec2(13, 0), 12);
    list->PathBezierQuadraticCurveTo(mid + ImVec2(0, 15), mid + ImVec2(-13, 0), 12);
    list->PathStroke(kTextDim, 2.5f, ImDrawFlags_Closed);
    list->AddCircleFilled(mid, 4, kTextDim, 12);
}

void Run(const PanelView& view) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    if (focus_first) focused_check = 0;
    if (Rehearsals(view, width)) return;
    if (view.checks.empty()) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        Put(list, regular, kRegularSize, at + ImVec2(kInset, kCalmTop), kTextDim, T("There is no list for this run.", "Não há lista para esta sessão."));
        ImGui::Dummy(ImVec2(width, kCalmTop + kRegularSize));
        return;
    }
    if (!view.run_title.empty()) RunHead(view, width);
    for (std::size_t i = 0; i < view.checks.size(); ++i) {
        const PanelCheck& check = view.checks[i];
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float not_ok_x = at.x + width - kNotOkWidth - kInset, ok_x = not_ok_x - kButtonGap - kOkWidth, text_x = at.x + kInset + kNumberWidth;
        const float wrap = std::max(ok_x - kButtonGap - text_x, 120.0f);
        const float text_height = Measure(medium, kMediumSize, check.text, wrap).y;
        const auto under = [&](const std::string& words) {
            return words.empty() ? 0 : kCheckLine + Measure(regular, kRegularSize, words, wrap - kCheckSign).y;
        };
        const float words_height = text_height + under(check.todo) + under(check.result);
        const float drawn = check.art.empty() ? 0 : kCheckArt + kButtonGap;
        const float row = std::max({kCheckRowMin, words_height + 2 * kCheckPad, drawn + kVerdictHeight + 2 * kCheckPad});
        if (InHand(at, at + ImVec2(width, row), i)) Lit(list, at + ImVec2(0, 3), at + ImVec2(width, row - 3));
        float y = at.y + (row - words_height) / 2;
        // A number to call it by, aloud.
        Put(list, light, kLightSize, {at.x + kInset, y + 6}, kTextDim, std::to_string(i + 1));
        Put(list, medium, kMediumSize, {text_x, y}, check.todo.empty() ? kText : kCyan, check.text, wrap);
        y += text_height;
        for (const bool result : {false, true}) {
            const auto& words = result ? check.result : check.todo;
            if (words.empty()) continue;
            CheckSign(list, {text_x + 12, y + kCheckLine + kRegularSize / 2 + 1}, result);
            Put(list, regular, kRegularSize, {text_x + kCheckSign, y + kCheckLine}, result ? kTextDim : kText, words, wrap - kCheckSign);
            y += under(words);
        }
        const float top = at.y + (row - kVerdictHeight + drawn) / 2;
        const float each = kCheckArt + kCheckArtGap, middle = (ok_x + not_ok_x + kNotOkWidth) / 2;
        for (std::size_t k = 0; k < check.art.size(); ++k)
            Drawing(list, check.art[k], {middle - each * static_cast<float>(check.art.size()) / 2 + each * static_cast<float>(k) + kCheckArtGap / 2, top - drawn}, kCheckArt);
        const std::string name = "check." + std::to_string(i);
        Record(name, at + ImVec2(kInset, 0), at + ImVec2(width - kInset, row));
        if (Button(name + ".ok", ImVec2(ok_x, top), ImVec2(kOkWidth, kVerdictHeight), Glyph::Text, "OK", check.mark == 1))
            actions.push_back({PanelAction::Kind::Mark, i, check.mark == 1 ? 0 : 1});
        const bool pass_focused = ImGui::IsItemFocused();
        if (Button(name + ".not_ok", ImVec2(not_ok_x, top), ImVec2(kNotOkWidth, kVerdictHeight), Glyph::Text, T("NOT OK", "FALHOU"), check.mark == 2, true, kOrange))
            actions.push_back({PanelAction::Kind::Mark, i, check.mark == 2 ? 0 : 2});
        if ((pass_focused || ImGui::IsItemFocused()) && focused_check != i + 1) {
            focused_check = i + 1;
            if (!settling) ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(at, at + ImVec2(width - kInset, row)),
                                ImGuiScrollFlags_KeepVisibleEdgeY | ImGuiScrollFlags_NoScrollParent);
        }
        Rule(list, at, width, at.y + row, kCyanFaint);
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, row));
    }
    focused_row = focused_check;
}

// Each control with what it does in the world, in full width, and below it in small what it does in a menu, when it does anything.
void Controls(const std::vector<PanelControl>& rows) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    const char* in_menu = T("IN A MENU", "NO MENU");
    const float tag = Spaced(nullptr, light, kKickerSize, {}, 0, in_menu) + 16;
    for (const PanelControl& control : rows) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (control.world.empty()) {  // the title of a situation
            constexpr float kTitle = kMediumSize + 40;
            Put(list, medium, kMediumSize, {at.x + kInset, at.y + 28}, kText, control.control);
            Rule(list, at, width, at.y + kTitle, kTealLine);
            ImGui::Dummy(ImVec2(width, kTitle));
            continue;
        }
        const float name_width = kControlName - 20, text_x = at.x + kInset + kControlName, text_width = width - kInset * 2 - kControlName;
        const float name_height = Measure(medium, kMediumSize, control.control, name_width).y;
        const float world_height = Measure(regular, kRegularSize, control.world, text_width).y;
        const float menu_height = control.menu.empty() ? 0 : Measure(light, kLightSize, control.menu, text_width - tag).y + 8;
        const float art_height = control.art.empty() ? 0 : kControlArt + kControlArtGap;
        const float row = std::max(kControlRowMin, std::max(name_height + art_height, world_height + menu_height) + 2 * kControlPad);
        Put(list, medium, kMediumSize, {at.x + kInset, at.y + kControlPad - 2}, kCyan, control.control, name_width);
        if (ImGui::IsRectVisible(at, at + ImVec2(width, row)))  // the drawings of all the rows at once are too many corners for one list
            for (std::size_t i = 0; i < control.art.size(); ++i)
                Drawing(list, control.art[i], at + ImVec2(kInset + static_cast<float>(i) * (kControlArt + kControlArtGap), kControlPad + name_height + kControlArtGap - 2), kControlArt);
        Put(list, regular, kRegularSize, {text_x, at.y + kControlPad}, kText, control.world, text_width);
        if (menu_height > 0) {
            const float y = at.y + kControlPad + world_height + 8;
            Spaced(list, light, kKickerSize, {text_x, y + (kLightSize - kKickerSize) / 2}, kTealLine, in_menu);
            Put(list, light, kLightSize, {text_x + tag, y}, kTextDim, control.menu, text_width - tag);
        }
        Rule(list, at, width, at.y + row, kCyanFaint);
        ImGui::Dummy(ImVec2(width, row));
    }
}
