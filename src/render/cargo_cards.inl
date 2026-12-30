// The label on a held box and the list of his cargo. Included after wrist_monitor.inl, for its glass, its dash and its kilograms.
namespace {

const char* CareName(core::CargoCare care, core::UiLanguage language) {
    using enum core::CargoCare;
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (care) {
        case Normal: return text("No special care", "Sem cuidado especial");
        case Fragile: return text("Fragile", "Frágil");
        case Delicate: return text("Delicate", "Delicado");
        case Danger: return text("Dangerous", "Perigoso");
        case Timefall: return text("Keep out of the rain", "Proteger da chuva");
        case Equipment: return text("Equipment", "Equipamento");
        case LivingThing: return text("Living thing", "Ser vivo");
        case KeepLevel: return text("Keep level", "Manter na horizontal");
        case Cool: return text("Keep cool", "Manter frio");
        case DangerCool: return text("Dangerous, keep cool", "Perigoso, manter frio");
    }
    return kMissingValue;
}

std::string LeftOf(std::optional<std::uint8_t> percent) { return percent ? std::to_string(*percent) + "%" : std::string(kMissingValue); }
ImU32 LeftInk(std::optional<std::uint8_t> percent) { return !percent ? kTextDim : *percent < 30 ? kOrange : kText; }

}  // namespace

void PanelUi::CargoLabel(const core::CargoFacts& facts, const std::optional<core::CargoGoal>& goal) {
    State::Layout data{State::StaticView::CargoLabel};
    data.pieces.rows[0].facts = facts;
    data.pieces.rows[0].facts.name = {};  // it is not shown, so another one is no reason to draw again
    data.piece_goal = goal;
    state_->Passive([&](ImDrawList* list) {
        auto* medium = state_->medium;
        constexpr float width = static_cast<float>(kCargoLabelWidth), left = 22, right = width - left;
        Card(list, {width, static_cast<float>(CargoLabelHeight(goal.has_value()))});
        const auto line = [&](float y, float size, const char* name, ImU32 ink, const std::string& value) {
            Put(list, medium, 30, {left, y + (size - 30) * .75f}, kTextDim, name);
            Put(list, medium, size, {right - Measure(medium, size, value).x, y}, ink, value);
        };
        line(8, 52, state_->T("Weight", "Peso"), facts.kilos ? kText : kTextDim,
             facts.kilos ? CargoMass(facts.kilos, state_->language) + " kg" : std::string(kMissingValue));
        if (facts.cased) {
            line(70, 40, state_->T("Case", "Caixa"), LeftInk(facts.box), LeftOf(facts.box));
            line(114, 40, state_->T("Contents", "Conteúdo"), LeftInk(facts.contents), LeftOf(facts.contents));
        } else line(92, 40, state_->T("Condition", "Estado"), LeftInk(facts.contents), LeftOf(facts.contents));
        Rule(list, {left, 0}, right - left, 164, kCyanLine);
        const std::string care = facts.care ? CareName(*facts.care, state_->language) : kMissingValue;
        const bool plain = !facts.care || *facts.care == core::CargoCare::Normal || *facts.care == core::CargoCare::Equipment;
        Put(list, medium, 34, {left, 170}, plain ? kText : kOrange, FitPlain(medium, 34, care, right - left));
        if (!goal) return;
        constexpr float under = static_cast<float>(kCargoLabelHeight);
        Rule(list, {left, 0}, right - left, under, kCyanLine);
        const auto way = goal->metres ? core::GoalDistance(*goal->metres, state_->language) : std::string(kMissingValue);
        const float edge = right - Measure(medium, 34, way).x;
        Put(list, medium, 34, {edge, under + 6}, kText, way);
        const auto name = goal->Name();
        Put(list, medium, 34, {left, under + 6}, name.empty() ? kTextDim : kText, FitPlain(medium, 34, name.empty() ? kMissingValue : name, edge - left - 16));
    }, data);
}

void PanelUi::CargoList(const core::CargoPage* page, unsigned lit, core::CargoNote note) {
    State::Layout data{State::StaticView::CargoList};
    data.number = lit;
    data.note = note;
    data.waiting = !page;
    if (page) data.pieces = *page;
    state_->Passive([&](ImDrawList* list) {
        auto *regular = state_->regular, *medium = state_->medium;
        constexpr float width = static_cast<float>(kCargoListWidth), height = static_cast<float>(kCargoListHeight);
        constexpr float left = 28, right = width - left, top = 76, step = 62, foot = top + step * core::CargoPage::kRows + 6;
        constexpr float kilos_end = right - 130, name_end = kilos_end - 120;
        WristGlass(list, {width, height});
        const auto ends = [&](ImFont* font, float size, float x, float y, ImU32 ink, std::string_view text) {
            Put(list, font, size, {x - Measure(font, size, text).x, y}, ink, text);
        };
        const bool vehicle = page && page->vehicle;  // the load of the one beside him, not his own
        Put(list, medium, 40, {left, 16}, kText, vehicle ? state_->T("On the vehicle", "No veículo") : state_->T("Cargo", "Carga"));
        ends(medium, 28, kilos_end, 28, kTextDim, "kg");
        ends(medium, 28, right, 28, kTextDim, state_->T("State", "Estado"));
        Rule(list, {left, 0}, right - left, top - 6, kCyanLine);
        const unsigned count = page ? std::min(page->count, core::CargoPage::kRows) : 0;
        if (!count) Put(list, regular, kRegularSize, {left, top + 10}, kTextDim, !page ? kMissingValue : vehicle ? state_->T("It carries no cargo", "Está sem carga") : state_->T("You carry no cargo", "Você não leva carga"));
        for (unsigned i = 0; i < count; ++i) {
            const auto& row = page->rows[i];
            const float y = top + step * static_cast<float>(i);
            // What does not fit the hand is dim, and stays on him.
            if (page->first + i == lit) Chosen(list, {left - 14, y}, {right + 14, y + step - 4}, row.fits ? kCyan : kOrange);
            const auto ink = row.fits ? kText : kTextOff;
            const auto name = row.facts.Name();
            if (row.settles) {
                Put(list, regular, kRegularSize, {left, y + 10}, ink, state_->T("Arrange the load", "Arrumar a carga"));
                continue;
            }
            const std::string words = WristText(regular, name) ? std::string(name) : std::string(state_->T("Cargo", "Carga"));
            Put(list, regular, kRegularSize, {left, y + 10}, ink, FitPlain(regular, kRegularSize, words, name_end - left));
            ends(regular, kRegularSize, kilos_end, y + 10, ink, CargoMass(row.facts.kilos, state_->language));
            ends(regular, kRegularSize, right, y + 10, row.fits ? LeftInk(row.facts.Wear()) : kTextOff, LeftOf(row.facts.Wear()));
        }
        Rule(list, {left, 0}, right - left, foot, kCyanFaint);
        const auto words = [&]() -> std::pair<std::string, ImU32> {
            switch (note) {
                case core::CargoNote::NoFit: return {state_->T("It does not fit your right hand", "Não cabe na sua mão direita"), kOrange};
                case core::CargoNote::Settled: return {state_->T("Load settled", "Carga arrumada"), kCyan};
                case core::CargoNote::InOrder: return {state_->T("The load was already settled", "A carga já estava arrumada"), kCyan};
                case core::CargoNote::NotSettled: return {state_->T("The load could not be settled now", "Não deu para arrumar a carga agora"), kOrange};
                case core::CargoNote::None: break;
            }
            if (state_->controls.Simple()) return {state_->T("Stick: choose   Grip: take", "Analógico: escolher   Grip: pegar"), kTextDim};
            return {std::string(state_->Name(core::ControlSlot::Turn)) + state_->T("  Choose    ", "  Escolher    ") +
                    state_->Cap(core::ControlSlot::GripRight) + state_->T("  Take", "  Pegar"), kTextDim};
        }();
        // What became of the load is the answer to a gesture that shows nothing else, so it is larger than what the controls do.
        const bool answer = note != core::CargoNote::None && note != core::CargoNote::NoFit;
        const float size = answer ? 36.f : 28.f;
        Put(list, medium, size, {left, foot + (answer ? 6.f : 12.f)}, words.second, FitPlain(medium, size, words.first, right - left - 130));
        if (count) ends(medium, 28, right, foot + 12, kTextDim, std::to_string(lit + 1) + " / " + std::to_string(page->total));
    }, data);
}
