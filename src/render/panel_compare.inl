// The forms of the picture, inside PanelUi::State: the group that names them, and the strip low in the view that changes them while the
// player looks at one place of the world, or one of the settings in their place.
bool OnStrip(const PanelView& view) const {
    return view.compare.strip && (view.compare.alone ? *view.compare.alone < view.settings.size() : !view.compare.forms.empty());
}

// The rows of the group: the strip first, then each form with the one in use lit. Returns one past the row with the focus of the stick,
// counted after the settings, or 0.
std::size_t Forms(const PanelView& view, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const auto& compare = view.compare;
    const ImVec2 size(2 * kStepWidth + kValueWidth, kButtonHeight);
    std::size_t focused = 0;
    for (std::size_t i = 0; i <= compare.forms.size(); ++i) {
        const std::size_t row = view.settings.size() + i;
        const ImVec2 at = ImGui::GetCursorScreenPos(), end = at + ImVec2(width, kSettingRow);
        if (InHand(at, end, row)) Lit(list, at + ImVec2(0, 3), end - ImVec2(0, 3));
        const ImVec2 button(end.x - kInset - size.x, at.y + (kSettingRow - size.y) / 2);
        const float words = button.x - 24 - (at.x + kInset);
        if (i == 0) {
            RowWords(list, at, words, T("Compare while you look", "Comparar olhando"),
                     T("This panel becomes a strip low in the view", "Este painel vira uma faixa baixa na vista"));
            if (Button("compare.start", button, size, Glyph::Text, T("Compare", "Comparar"))) actions.push_back({PanelAction::Kind::Compare});
        } else {
            const auto& form = compare.forms[i - 1];
            const bool other = i - 1 != compare.now;
            RowWords(list, at, words, form.name, form.hint);
            if (Choice("compare.form." + std::to_string(i - 1), button, size, other ? T("Use", "Usar") : T("In use", "Em uso"), other))
                actions.push_back({PanelAction::Kind::Form, i - 1});
        }
        if (ImGui::IsItemFocused()) focused = row + 1;
        Rule(list, at, width, end.y, kCyanFaint);
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, kSettingRow));
    }
    if (!compare.pixels.empty()) PixelLine(list, compare.pixels, width);
    return focused;
}

// The parts on one line, or on as many as they need: a size is never torn in two.
void PixelLine(ImDrawList* list, const std::vector<std::string>& parts, float width) {
    std::vector<std::string> lines{{}};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto part = parts[i] + (i + 1 < parts.size() ? "," : "");
        auto& line = lines.back();
        if (line.empty()) line = part;
        else if (Measure(light, kLightSize, line + " " + part).x <= width - 2 * kInset) line += " " + part;
        else lines.push_back(part);
    }
    constexpr float kAir = 4;
    const float high = static_cast<float>(lines.size()) * (kLightSize + kAir) - kAir;
    const float gap = std::clamp(ImGui::GetContentRegionAvail().y - high, 0.0f, 12.0f);  // under four forms there is room for one line and no more
    const ImVec2 at = ImGui::GetCursorScreenPos() + ImVec2(kInset, gap);
    for (std::size_t i = 0; i < lines.size(); ++i) Put(list, light, kLightSize, at + ImVec2(0, static_cast<float>(i) * (kLightSize + kAir)), kTextDim, lines[i]);
    ImGui::Dummy(ImVec2(width, gap + high));
}

// The form before or after the one in use, round and round.
void StepForm(const PanelCompare& compare, bool on) {
    const std::size_t count = compare.forms.size();
    actions.push_back({PanelAction::Kind::Form, (compare.now + (on ? 1 : count - 1)) % count});
}

// The setting that the strip changes, one step.
void StepAlone(const PanelView& view, bool on) {
    const std::size_t row = *view.compare.alone;
    if (on ? view.settings[row].more : view.settings[row].less) actions.push_back({on ? PanelAction::Kind::More : PanelAction::Kind::Less, row});
}

void MarkBest(const PanelCompare& compare) {
    if (!compare.saved) actions.push_back({PanelAction::Kind::Best, compare.now});
}

// What works on the strip with the arm down: the stick to a side, once for each push, and A. The laser clicks with the trigger alone, so A
// means the same wherever the hand points, and it is seen only on the bar. A setting has no best: there A does nothing.
void PlayStrip(PanelInput& input, const PanelView& view) {
    const float x = input.stick_x, across = std::abs(x), along = std::abs(input.stick_y);
    if (std::max(across, along) <= kStickOff) stick_spent = false;
    else if (!stick_spent && across > kStickOn && across > along) {
        stick_spent = true;
        if (view.compare.alone) StepAlone(view, x > 0);
        else StepForm(view.compare, x > 0);
    }
    if (input.accept && !accept_down && !view.compare.alone) MarkBest(view.compare);
    accept_down = std::exchange(input.accept, false);
    if (input.pointer && (*input.pointer)[1] < kStripTop) input.pointer.reset();
}

// A button of the strip: the plate of what works it without the laser, and what it does.
bool StripButton(const char* name, float x, float width, const char* plate, std::string_view does, bool chosen = false) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 at(x, kStripTop + kStripButtons);
    const bool pressed = Button(name, at, {width, kStripButton}, Glyph::Text, {}, chosen);
    const float plate_wide = PlateWidth(medium, kPlateSize, kPlateHeight, plate) + 12;
    const auto fit = FitPlain(regular, kRegularSize, does, width - plate_wide - 2 * kInset);
    const float left = x + (width - plate_wide - Measure(regular, kRegularSize, fit).x) / 2;
    Plate(list, medium, kPlateSize, {left, at.y + (kStripButton - kPlateHeight) / 2}, kPlateHeight, plate);
    Put(list, regular, kRegularSize, {left + plate_wide, at.y + (kStripButton - kRegularSize) / 2 - 1}, chosen ? kTextOnCyan : kText, fit);
    return pressed;
}

// The form before or after, with an arrow on the side that the stick is pushed to.
bool StepButton(const char* name, float x, float width, std::string_view does, bool on) {
    constexpr float kArrow = 10, kAir = 16;
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 at(x, kStripTop + kStripButtons);
    const bool pressed = Button(name, at, {width, kStripButton}, Glyph::Text, {});
    const float word = Measure(regular, kRegularSize, does).x, left = x + (width - word - kArrow - kAir) / 2;
    const ImVec2 tip(on ? left + word + kAir + kArrow : left, at.y + kStripButton / 2);
    const float back = on ? -kArrow : kArrow;
    for (const float side : {-kArrow, kArrow}) list->AddLine(tip, tip + ImVec2(back, side), kText, kSignLine);
    Put(list, regular, kRegularSize, {on ? left : left + kArrow + kAir, at.y + (kStripButton - kRegularSize) / 2 - 1}, kText, does);
    return pressed;
}

// The setting that the strip changes, as its row has it: -, the value over its bar, +, and the control that does both.
void StripSetting(const PanelView& view, float x) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const std::size_t row = *view.compare.alone;
    const auto& setting = view.settings[row];
    const std::string name = "setting." + std::to_string(row);
    const float top = kStripTop + kStripButtons, middle = top + kStripButton / 2, centre = x + kStepWidth + kValueWidth / 2;
    const ImVec2 size(kStepWidth, kStripButton);
    if (Button(name + ".less", {x, top}, size, Glyph::Minus, {}, false, setting.less)) StepAlone(view, false);
    if (Button(name + ".more", {x + kStepWidth + kValueWidth, top}, size, Glyph::Plus, {}, false, setting.more)) StepAlone(view, true);
    const auto value = FitPlain(medium, kMediumSize, setting.value, kValueWidth - 2 * kButtonGap);
    Put(list, medium, kMediumSize, {centre - Measure(medium, kMediumSize, value).x / 2, middle - kMediumSize / 2 - 12}, kText, value);
    if (setting.share >= 0) Gauge(list, {centre - kGaugeWidth / 2, middle + 18}, kGaugeWidth, 10, setting.share);
    Plate(list, medium, kPlateSize, {x + 2 * kStepWidth + kValueWidth + kInset, middle - kPlateHeight / 2}, kPlateHeight, T("STICK", "ANALÓGICO"));
}

// One bar at the foot of the picture and nothing above it, so that he sees what he compares: which form it is and how it goes, then what
// he can do, each with the control that does it.
void Strip(const PanelView& view) {
    const auto& compare = view.compare;
    ImDrawList* list = ImGui::GetWindowDrawList();
    Pane(list, {0, kStripTop}, {kWidth, kHeight});
    const float y = kStripTop + kStripWords, small_y = y + kMediumSize - kLightSize - 2;
    const std::size_t now = compare.alone ? 0 : std::min(compare.now, compare.forms.size() - 1);
    const std::string place = compare.alone ? "" : std::to_string(now + 1) + T(" of ", " de ") + std::to_string(compare.forms.size());
    const float room = kStripFacts - kStripSide - Measure(light, kLightSize, place).x - 2 * kInset - 16;
    const auto name = FitPlain(medium, kMediumSize, compare.alone ? view.settings[*compare.alone].label : compare.forms[now].name, room);
    Put(list, medium, kMediumSize, {kStripSide, y}, kText, name);
    Put(list, light, kLightSize, {kStripSide + Measure(medium, kMediumSize, name).x + 16, small_y}, kTextDim, place);
    float x = kStripFacts;
    for (const auto& fact : compare.facts) {
        Put(list, light, kLightSize, {x, small_y}, kText, fact);
        x += Measure(light, kLightSize, fact).x + 30;
    }
    Put(list, light, kLightSize, {kWidth - kStripSide - Measure(light, kLightSize, compare.state).x, small_y}, kCyan, compare.state);

    constexpr float kStep = 184, kBest = 330;
    const char* stick = T("STICK", "ANALÓGICO");
    x = kStripSide;
    const float back = kWidth - kStripSide - kBest, best = back - kButtonGap - kBest;
    if (StripButton("compare.back", back, kBest, Cap(Slot::Back), T("Back to the panel", "Voltar ao painel"))) actions.push_back({PanelAction::Kind::Whole});
    if (compare.alone) return StripSetting(view, x);
    if (StepButton("compare.previous", x, kStep, T("Previous", "Anterior"), false)) StepForm(compare, false);
    x += kStep + kInset;
    x += Plate(list, medium, kPlateSize, {x, kStripTop + kStripButtons + (kStripButton - kPlateHeight) / 2}, kPlateHeight, stick) + kInset;
    if (StepButton("compare.next", x, kStep, T("Next", "Próxima"), true)) StepForm(compare, true);
    if (StripButton("compare.best", best, kBest, Cap(Slot::Confirm), compare.saved ? T("Saved", "Anotado") : T("This one is best", "Esta é a melhor"), compare.saved)) MarkBest(compare);
}
