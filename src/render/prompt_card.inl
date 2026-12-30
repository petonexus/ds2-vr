// The short list of what the game offers to a hand that reaches out (issue 152). Included after cargo_cards.inl, for its glass and its
// lit row, and after panel_guides.inl, for the plate of a button.
namespace {

// The mod's own words where the game's cannot be read, by the key of the prompt (the hook map has them).
const char* PromptName(core::UiLanguage language, const core::Prompt& prompt) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (prompt.key) {
        case 0x05: return text("Get on", "Subir");
        case 0x08: case 0x6E: return text("Access terminal", "Acessar terminal");
        case 0x09: return text("Transfer cargo", "Transferir carga");
        case 0x2C: return text("Set marker", "Pôr marcador");
        case 0x2D: return text("Take marker off", "Tirar marcador");
        case 0x48: return text("Repair vehicle", "Consertar veículo");
        case 0x4A: return text("Use ladder", "Usar escada");
        case 0x9C: return text("Put on the board", "Pôr na prancha");
        case 0xCB: return text("Use structure", "Usar estrutura");
        case 0x118: return text("Refill water", "Reabastecer água");
        case 0x156: return text("Hide", "Esconder-se");
        case 0x157: return text("Come out", "Sair");
        default: return text("Use", "Usar");
    }
}

}  // namespace

void PanelUi::PromptList(const core::PromptCard& card) {
    State::Layout data{State::StaticView::Prompts};
    data.prompts = card;
    state_->Passive([&](ImDrawList* list) {
        auto *medium = state_->medium, *light = state_->light;
        constexpr float width = static_cast<float>(kPromptsWidth), right = width - 24;
        const auto count = std::min(card.list.count, core::PromptList::kMost);
        WristGlass(list, {width, static_cast<float>(PromptsHeight(count))});
        for (std::size_t i = 0; i < count; ++i) {
            const auto& prompt = card.list.items[i];
            const float y = 12 + static_cast<float>(kPromptRow * i);
            // One that he can press only with the button itself is dim, and the hand does nothing there.
            if (i == card.lit) Chosen(list, {12, y}, {width - 12, y + kPromptRow - 6}, prompt.ready ? kCyan : kOrange);
            const auto ink = prompt.ready ? kText : kTextOff;
            const char* key = core::ControllerLetter(prompt);
            using enum core::ControlSlot;
            if (*key) key = state_->Cap(*key == 'A' ? Confirm : *key == 'B' ? Back : *key == 'X' ? Interact : Weapon);
            const float plate = Plate(list, medium, key[0] && key[1] ? kPlateSize : kMediumSize, {24, y + 6}, 52, key);
            const float name_at = std::max(96.f, 36.f + plate);
            const auto own = card.Name(i);
            const std::string name = !own.empty() && WristText(medium, own) ? std::string(own) : PromptName(state_->language, prompt);
            const auto* how = prompt.hold ? state_->T("HOLD", "SEGURE") : state_->T("TAP", "TOQUE");
            const float how_at = right - Measure(light, kLightSize, how).x;
            Put(list, medium, kMediumSize, {name_at, y + 8}, ink, FitPlain(medium, kMediumSize, name, how_at - 16 - name_at));
            Put(list, light, kLightSize, {how_at, y + 18}, prompt.ready ? kCyan : kTextOff, how);
        }
        const float foot = 12 + static_cast<float>(kPromptRow * count);
        const bool ready = card.lit < count && card.list.items[card.lit].ready;
        const auto* hint = !ready ? state_->T("Only with the button now", "Agora só pelo botão")
                                  : state_->T("Hand up or down: choose   Close: use", "Mão sobe/desce: escolher   Fechar: usar");
        Put(list, light, kLightSize, {24, foot + 6}, ready ? kTextDim : kOrange, FitPlain(light, kLightSize, hint, right - 24));
    }, data);
}
