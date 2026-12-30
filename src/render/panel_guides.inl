// Game interaction hints and the equipment wheel.
static const char* ProjectName(core::UiLanguage language, unsigned category) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (category) {
        case 2: return text("Safe house", "Abrigo seguro");
        case 3: return text("Postbox", "Caixa postal");
        case 4: return text("Watchtower", "Torre de observação");
        case 5: return text("Catapult", "Catapulta");
        case 6: return text("Generator", "Gerador");
        case 7: return text("Timefall shelter", "Abrigo temporal");
        case 9: return text("Zip-line", "Tirolesa");
        case 12: return text("Bridge", "Ponte");
        case 15: return text("Chiral bridge", "Ponte quiral");
        case 16: return text("Jump ramp", "Rampa de salto");
        case 20: return text("Fast travel", "Viagem rápida");
        case 26: return text("Boring machine", "Perfuratriz");
        default: return nullptr;
    }
}

// An action of the wheel: its name, and below it what it is for.
static std::array<const char*, 2> ActionName(core::UiLanguage language, core::WheelAction action) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (action) {
        using enum core::WheelAction;
        case LookFar: return {text("Look far", "Ver longe"), text("4x closer", "4x mais perto")};
        case Photo: return {text("Photo", "Foto"), text("In 3 seconds", "Em 3 segundos")};
        case CallOut: return {text("Call or like", "Chamar ou curtir"), text("The game picks", "O jogo escolhe")};
        case Mark: return {text("Mark a place", "Marcar lugar"), text("Where you look", "Onde você olha")};
        case SensorLight: return {text("Sensor light", "Luz do sensor"), text("On or off", "Liga e desliga")};
        case Rest: return {text("Rest", "Descansar"), text("Sit down", "Sentar")};
        case FloatingCarrier: return {text("Carrier", "Flutuador"), text("Fold or open", "Abre e fecha")};
        case Sign: return {text("Sign", "Placa"), text("Choose one", "Escolher uma")};
        default: return {text("Action", "Ação"), ""};
    }
}

static const char* SignGroupName(core::UiLanguage language, core::SignGroup group) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (group) {
        using enum core::SignGroup;
        case Symbols: return text("Symbols", "Símbolos");
        case Places: return text("Places", "Lugares");
        case Fun: return text("Fun", "Diversão");
        case Talk: return text("Messages", "Recados");
        case Help: return text("Calls for help", "Pedir ajuda");
        default: return text("Signs", "Placas");
    }
}

// Why a sign stays dark, in the middle of the wheel.
static const char* SignRefusalText(core::UiLanguage language, core::SignRefusal refusal) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (refusal) {
        using enum core::SignRefusal;
        case TooClose: return text("Another sign is too near", "Outra placa muito perto");
        case NoPlace: return text("No place for it here", "Aqui não dá");
        case TooMany: return text("You have too many", "Você já tem muitas");
        case OnlineOnly: return text("Only while online", "Só com internet");
        default: return text("Not possible now", "Agora não dá");
    }
}

// An Item for which the game's own words could not be read.
static const char* ItemName(core::UiLanguage language, unsigned detail) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (detail) {
        case 19: return text("Machine", "Máquina");
        case 20: return text("Companion", "Companheiro");
        case 21: return text("Disc", "Disco");
        case 37: return text("Spray", "Spray");
        default: return text("Item", "Item");
    }
}

static const char* FirearmTypeName(core::UiLanguage language, unsigned detail) {
    const auto text = [&](const char* en, const char* pt) { return core::UiText(language, en, pt); };
    switch (detail) {
        case 1: return text("Assault rifle", "Fuzil de assalto");
        case 2: return text("Sniper rifle", "Fuzil de precisão");
        case 3: return text("Submachine gun", "Submetralhadora");
        case 4: return text("Light machine gun", "Metralhadora leve");
        case 5: return text("Heavy machine gun", "Metralhadora pesada");
        case 6: return text("Shotgun", "Escopeta");
        case 7: return text("Handgun", "Pistola");
        case 8: return text("Blood handgun", "Pistola de sangue");
        case 9: return text("Bola gun", "Boleadeira");
        case 10: return text("Sticky gun", "Arma adesiva");
        case 11: return text("Maser gun", "Arma Maser");
        case 12: return text("Rail gun", "Canhão eletromagnético");
        case 13: return text("Grenade launcher", "Lança-granadas");
        case 14: return text("Rocket launcher", "Lança-foguetes");
        case 15: return text("Missile launcher", "Lança-mísseis");
        default: return nullptr;
    }
}

bool PanelUi::ProjectGuide(unsigned category, bool can_cycle) {
    const auto* project = ProjectName(state_->language, category);
    if (!project) return false;
    State::Layout data{State::StaticView::Project, category};
    data.shortcuts = can_cycle;
    state_->Passive([&](ImDrawList* list) {
        Card(list, {kProjectWidth, kProjectHeight});
        const auto name = FitPlain(state_->medium, kMediumSize, project, kProjectWidth - 24);
        const auto letters = Measure(state_->medium, kMediumSize, name.c_str());
        const float name_height = can_cycle ? 58.f : static_cast<float>(kProjectHeight);
        Put(list, state_->medium, kMediumSize, {(kProjectWidth - letters.x) * .5f, (name_height - letters.y) * .5f},
            kText, name.c_str());
        if (can_cycle) {
            constexpr float size = 28.f;
            const auto text = state_->controls.Simple() ? state_->T("Tap X for next project", "Toque X: próximo projeto") :
                              std::string(state_->Cap(core::ControlSlot::Interact)) + state_->T("  Next project", "  Próximo projeto");
            const auto hint = FitPlain(state_->regular, size, text, kProjectWidth - 24);
            Put(list, state_->regular, size, {(kProjectWidth - Measure(state_->regular, size, hint).x) * .5f, 65.f}, kCyan, hint);
        }
    }, data);
    return true;
}

void PanelUi::FrameCounter(const core::FpsReading& sample, unsigned hz, unsigned sheet_width, unsigned sheet_height) {
    state_->Passive([&](ImDrawList* list) {
        constexpr float step = kFpsWidth / 3.f;
        list->AddRectFilled({0, 0}, {kFpsWidth, kFpsHeight}, kGlass, 10);
        list->AddLine({16, 44}, {kFpsWidth - 16, 44}, kCyanLine, 2);
        list->AddLine({step, 54}, {step, kFpsHeight - 16}, kCyanFaint, 2);
        if (sample.ready && !sample.external) {
            const auto of = state_->T("of", "de");
            const float left = step * 2 - .5f * Measure(state_->regular, kRegularSize, of).x;
            Put(list, state_->regular, kRegularSize, {left, 63}, kTextDim, of);
        } else {
            list->AddLine({step * 2, 54}, {step * 2, kFpsHeight - 16}, kCyanFaint, 2);
        }
        const auto title = sample.external ? "FPS  /  OFXR" : "FPS  /  OpenXR";
        Put(list, state_->regular, kRegularSize, {16, 4}, kCyan, title);
        const auto rate = (hz ? std::to_string(hz) : "--") + " Hz";
        const float right = kFpsWidth - 16 - Measure(state_->regular, kRegularSize, rate).x;
        Put(list, state_->regular, kRegularSize, {right, 4}, kText, rate);
        if (sample.ready && sample.peak_ms) {
            const auto gap = sample.peak_ms >= 10000 ? "10 s+" : std::to_string(sample.peak_ms) + " ms";
            const auto peak = state_->T("Peak ", "Pico ") + gap;
            const auto left = 16 + Measure(state_->regular, kRegularSize, title).x;
            const auto width = Measure(state_->regular, kRegularSize, peak).x;
            Put(list, state_->regular, kRegularSize, {(left + right - width) * .5f, 4}, kText, peak);
        }
        const auto column = [&](float x, const char* label, unsigned count, bool available) {
            const auto number = available && sample.ready ? std::to_string(count) : "--";
            constexpr float digits = 60;
            const auto w = Measure(state_->medium, digits, number).x;
            Put(list, state_->medium, digits, {x - .5f * w, 48}, kText, number);
            const auto length = Measure(state_->regular, kRegularSize, label).x;
            Put(list, state_->regular, kRegularSize, {x - .5f * length, 110}, kCyan, label);
        };
        column(step * .5f, state_->T("Original", "Originais"), sample.originals, true);
        column(step * 1.5f, state_->T("Generated", "Gerados"), sample.generated, !sample.external);
        column(step * 2.5f, state_->T("Submitted", "Enviados"), sample.submitted, true);
    }, {.view = State::StaticView::Fps, .number = hz, .fps = sample},
       {static_cast<float>(sheet_width), static_cast<float>(sheet_height)});
}

void PanelUi::InteractionGuide(Interaction action) {
    using enum Interaction;
    if (IsRoomGuide(action)) {
        const auto morning = state_->T("Sleep until morning", "Dormir até de manhã");
        const auto night = state_->T("Sleep until night", "Dormir até de noite");
        const auto first = action == RoomSleep ? state_->T("Sleep", "Dormir") :
                           action == RoomPack ? state_->T("Customize backpack", "Personalizar a mochila") :
                           action == RoomMorning || action == RoomMorningNight ? morning : night;
        const auto second = action == RoomMorningNight ? night : action == RoomNightMorning ? morning : nullptr;
        state_->Passive([&](ImDrawList* list) {
            Card(list, {kRideWidth, kRideHeight}, kCyan);
            // Equal weight for both offers. Only the game can put one of them in focus.
            const float width = std::max(Measure(state_->medium, kMediumSize, first).x,
                                         second ? Measure(state_->medium, kMediumSize, second).x : 0.f);
            const float size = std::min(second ? 34.f : kMediumSize, kMediumSize * (kRideWidth - 28.f) / width);
            const auto line = [&](const char* text, float centre) {
                const auto span = Measure(state_->medium, size, text);
                Put(list, state_->medium, size, {(kRideWidth - span.x) * .5f, centre - span.y * .5f}, kText, text);
            };
            line(first, second ? 22.f : kRideHeight * .5f);
            if (second) line(second, 60.f);
        }, {State::StaticView::Ride, static_cast<unsigned>(action)});
        return;
    }
    const bool no_pause = action == SceneNoPause || action == SceneRead;
    const bool refused = action == CargoDoesNotFit || action == VehicleLoaded || action == CanteenEmpty || no_pause;
    const bool hold = action == Terminal || action == Construction;
    const auto target = action == VehicleLoaded ? state_->T("Take its cargo off first", "Tire a carga dele antes") :
                        action == CanteenEmpty ? state_->T("The canteen is empty", "O cantil está vazio") :
                        no_pause ? state_->T("No pause in this scene", "Esta cena não pausa") :
                        refused ? state_->T("Load does not fit", "A carga não cabe") :
                        action == Truck ? state_->T("Enter truck", "Entrar no caminhão") :
                        action == Motorcycle ? state_->T("Ride motorcycle", "Subir na moto") :
                        action == Terminal || action == TerminalTap || action == RingTerminal ? state_->T("Access terminal", "Acessar terminal") :
                        action == LadderTap ? state_->T("Use ladder", "Usar escada") :
                        action == RopeRelease ? state_->T("Let go of the rope", "Soltar a corda") :
                        state_->T("Use structure", "Usar estrutura");
    state_->Passive([&](ImDrawList* list) {
        Card(list, {kRideWidth, kRideHeight}, refused ? kOrange : kCyan);
        if (refused) {
            const auto name = FitPlain(state_->medium, kMediumSize, target, kRideWidth - 24);
            const auto size = Measure(state_->medium, kMediumSize, name.c_str());
            Put(list, state_->medium, kMediumSize, {(kRideWidth - size.x) * .5f, action == SceneRead ? 5.f : (kRideHeight - size.y) * .5f},
                kText, name.c_str());
            if (action == SceneRead) {
                const auto hint = state_->T("Hand by ear for full view", "Mão na orelha para ver tudo");
                const auto text = Measure(state_->light, kLightSize, hint);
                Put(list, state_->light, kLightSize, {(kRideWidth - text.x) * .5f, 46}, kCyan, hint);
            }
            return;
        }
        if (action == RingTerminal) {
            Put(list, state_->light, kLightSize, {20, 8}, kCyan, state_->T("TOUCH YOUR WRIST", "TOQUE O PULSO"));
            Put(list, state_->medium, kMediumSize, {19, 35}, kText, target);
            return;
        }
        const char* key = state_->Cap(core::ControlSlot::Interact);
        const float offset = 36 + Plate(list, state_->medium, key[1] ? kPlateSize : kMediumSize, {16, 14}, 56, key);
        Put(list, state_->light, kLightSize, {offset, 8}, kCyan, hold ? state_->T("HOLD", "SEGURE") : state_->T("TAP", "TOQUE"));
        Put(list, state_->medium, kMediumSize, {offset - 1, 35}, kText, FitPlain(state_->medium, kMediumSize, target, kRideWidth - offset - 10));
    }, {State::StaticView::Ride, static_cast<unsigned>(action)});
}

bool PanelUi::Tip(const core::Lesson& lesson) {
    state_->Passive([&](ImDrawList* list) {
        constexpr float kArt = 96, kWords = 122, kRoom = static_cast<float>(kTipWidth) - kWords - 14;
        using enum core::ControlSlot;
        std::string how = lesson.How(state_->language), what = lesson.What(state_->language);
        const auto art = core::ControlNamed(lesson.art);
        const auto picture = art == core::ControlArt::None ? lesson.art : core::ControlName(core::PhysicalArt(art, state_->controls));
        if (!state_->controls.Simple()) {
            const auto cap = [&](core::ControlSlot slot) { return std::string(state_->Cap(slot)); };
            if (lesson.art == "A") how = cap(Confirm) + state_->T(" NEAR CARGO", " JUNTO À CARGA");
            if (lesson.art == "BMagazine") how = state_->Name(Back);
            if (lesson.art == "RightTrigger") {
                how = state_->Name(Fire);
                what = cap(Aim) + state_->T(" brakes", " freia");
            }
            if (lesson.art == "RightGrip" && lesson.taken == core::Taken::Gun) {
                how = state_->T("Aim with ", "Mire com ") + cap(GripRight);
                what = state_->T("Fire with ", "Atire com ") + cap(Fire);
            }
            if (lesson.art == "Plant") how = cap(Aim) + state_->T(" + STRIKE DOWN", " + GOLPE");
            if (lesson.art == "GunAway") how = cap(GripRight) + state_->T(" AT HIP", " NO QUADRIL");
            if (lesson.art == "Spray" || (lesson.taken == core::Taken::Grenade && lesson.when == core::Lesson::When::ByButton))
                how = cap(GripRight) + " + " + cap(Fire);
            if (lesson.art == "Grenade") how = cap(GripRight) + state_->T(", SWING, RELEASE", ", BALANCE E SOLTE");
        }
        const auto first = FitPlain(state_->light, kLightSize, how, kRoom), second = FitPlain(state_->medium, kMediumSize, what, kRoom);
        state_->tip_fits = first == how && second == what;
        Card(list, {kTipWidth, kTipHeight});
        Drawing(list, core::ReadArt(core::ArtNamed(picture)), {12, 5}, kArt);
        Put(list, state_->light, kLightSize, {kWords + 1, 17}, kCyan, first);
        Put(list, state_->medium, kMediumSize, {kWords, 50}, kText, second);
    }, {State::StaticView::Tip, static_cast<unsigned>(&lesson - core::Lessons().data())});
    return state_->tip_fits;
}

bool PanelUi::WheelTip(core::WheelCue cue) {
    const bool first = cue == core::WheelCue::Look;
    State::Layout layout{State::StaticView::Tip};
    layout.wheel_cue = cue;
    state_->Passive([&](ImDrawList* list) {
        const auto title = first ? state_->T("1/4   EQUIPMENT WHEEL", "1/4   EQUIPAMENTOS") :
                                   state_->T("4/4   NEXT WEAPON", "4/4   PRÓXIMA ARMA");
        using enum core::ControlSlot;
        std::string move = first ? state_->T("Look at your left wrist", "Olhe o pulso esquerdo") :
                                   state_->T("Hold left Grip and tap Y", "Grip esquerdo + toque em Y");
        std::string hint = first ? state_->T("Skip in Menu > Guide", "Pular em Menu > Guia") :
                                   state_->T("Y alone draws or holsters", "Só Y saca ou guarda");
        if (!first && !state_->controls.Simple()) {
            move = std::string(state_->Cap(GripLeft)) + " + " + state_->Cap(Weapon);
            hint = std::string(state_->Cap(Weapon)) + state_->T("  Draw or holster", "  Sacar ou guardar");
        }
        Card(list, {kTipWidth, kTipHeight});
        const auto icon = first ? core::ControlArt::Wheel : core::PhysicalArt(core::ControlArt::Y, state_->controls);
        Drawing(list, core::ReadArt(core::ControlText(icon)), {12, 6}, 96);
        state_->tip_fits = true;
        const auto line = [&](ImFont* font, float size, float y, ImU32 ink, const char* text) {
            state_->tip_fits &= Measure(font, size, text).x <= kTipWidth - 126;
            Put(list, font, size, {116, y}, ink, text);
        };
        line(state_->light, 25, 9, kCyan, title);
        line(state_->medium, 32, 38, kText, move.c_str());
        line(state_->regular, 25, 75, kText, hint.c_str());
    }, layout);
    return state_->tip_fits;
}

void PanelUi::LikeSign() {
    state_->Passive([&](ImDrawList* list) {
        constexpr float half = kCountSize * .5f, art = 112;
        list->AddCircleFilled({half, half}, half - 4, kGlass, 64);
        list->AddCircle({half, half}, half - 8, kCyan, 64, 5);
        Drawing(list, core::ReadArt(core::ArtNamed("ThumbUp")), {half - art * .5f, half - art * .5f}, art);
    }, {State::StaticView::Like});
}

void PanelUi::ZiplineGuide(unsigned selected, unsigned count) {
    const auto destination = std::string(state_->T("Destination ", "Destino "))
        + std::to_string(selected) + " / " + std::to_string(count);
    state_->Passive([&](ImDrawList* list) {
        Card(list, {kRideWidth, kRideHeight});
        Put(list, state_->medium, kMediumSize, {16, 6}, kText, destination.c_str());
        Put(list, state_->light, kLightSize, {17, 48}, kCyan, std::string(state_->Cap(core::ControlSlot::Confirm)) + state_->T("  Confirm", "  Confirmar"));
        Put(list, state_->light, kLightSize, {197, 48}, kCyan, std::string(state_->Cap(core::ControlSlot::Back)) + state_->T("  Cancel", "  Cancelar"));
    }, {State::StaticView::Zipline, (count << 8) | selected});
}

void PanelUi::Observer(unsigned sector) {
    sector %= 24;
    state_->Passive([&](ImDrawList* list) {
        const ImVec2 center{kCountSize * .5f, kCountSize * .5f};
        const float angle = sector * (6.2831853f / 24);
        const ImVec2 ray{std::sin(angle), -std::cos(angle)}, side{-ray.y, ray.x};
        constexpr auto dark = IM_COL32(14, 20, 24, 245), amber = IM_COL32(255, 201, 72, 255);
        list->AddCircleFilled(center, 48, dark, 48);
        list->AddEllipse(center, {32, 19}, amber, 0, 36, 5, ImDrawFlags_StrokeCenter);
        list->AddCircleFilled(center, 11, amber, 24);
        for (const float pad : {5.f, 0.f}) {
            const auto base = center + ray * (48 - pad), span = side * (18 + pad);
            list->AddTriangleFilled(center + ray * (72 + pad), base + span, base - span, pad ? dark : amber);
        }
    }, {State::StaticView::Observer, sector});
}

void PanelUi::LadderAimDot() {
    state_->Passive([](ImDrawList* list) {
        const ImVec2 center{kAimDotSize * .5f, kAimDotSize * .5f};
        list->AddCircleFilled(center, 14, IM_COL32(0, 0, 0, 230), 32);
        list->AddCircleFilled(center, 9, IM_COL32(255, 255, 255, 255), 32);
    }, {State::StaticView::LadderDot});
}

void PanelUi::PlaceMark(bool refused) {
    state_->Passive([&](ImDrawList* list) {
        // Bright inside black, so one of the two stands out on snow, on sand and at night.
        constexpr ImU32 key = IM_COL32(0, 0, 0, 255);
        const ImU32 light = refused ? kOrange : kCyan;
        const ImVec2 spot{kMarkWidth * .5f, kMarkHeight * (1 - core::kMarkFoot)}, ring{104, 34};
        const auto shape = [&](ImU32 ink, ImU32 post, float extra) {
            list->AddEllipse(spot, ring, ink, 0, 48, 10 + extra, ImDrawFlags_StrokeCenter);
            list->AddLine(spot, {spot.x, 34}, post, 12 + extra);
            list->AddCircleFilled({spot.x, 34}, 14 + extra / 2, post);
            if (!refused) return;
            list->AddLine(spot - ImVec2(56, 32), spot + ImVec2(56, 32), ink, 10 + extra);
            list->AddLine(spot + ImVec2(-56, 32), spot + ImVec2(56, -32), ink, 10 + extra);
        };
        shape(key, key, 12);
        shape(light, kText, 0);
    }, {State::StaticView::Mark, refused});
}

unsigned PanelUi::EdgeLight(float left, float right, float apart) {
    // In steps, so a hand that comes near does not draw a new picture for every hair's breadth.
    constexpr unsigned kSteps = 12;
    const auto steps = [](float light) { return static_cast<unsigned>(std::lround(std::clamp(light, 0.f, 1.f) * kSteps)); };
    const std::array hands{steps(left), steps(right)};
    const auto gap = static_cast<unsigned>(std::lround(std::clamp(apart, 0.f, 4.f) * kEdgeWidth));
    static_assert(5 * kEdgeWidth <= kPanelWidth);
    state_->Passive([&](ImDrawList* list) {
        constexpr int kParts = 16;
        constexpr float width = kEdgeWidth, middle = kEdgeHeight * .5f;
        for (std::size_t side = 0; side < hands.size(); ++side) {
            if (!hands[side]) continue;
            const float strength = 255 * static_cast<float>(hands[side]) / static_cast<float>(kSteps);
            const float start = side ? static_cast<float>(gap) : 0;
            const auto ink = [&](float across, float part) {
                const float fade = 1 - across * across;  // nothing left at either end
                return IM_COL32(205, 240, 255, static_cast<int>(strength * part * fade * fade));
            };
            for (int i = 0; i < kParts; ++i) {
                const float from = static_cast<float>(i) / kParts, to = static_cast<float>(i + 1) / kParts;
                const float a = 2 * from - 1, b = 2 * to - 1, x0 = start + width * from, x1 = start + width * to;
                const auto band = [&](float half, float part) {
                    list->AddRectFilledMultiColor({x0, middle - half}, {x1, middle}, ink(a, 0), ink(b, 0), ink(b, part), ink(a, part));
                    list->AddRectFilledMultiColor({x0, middle}, {x1, middle + half}, ink(a, part), ink(b, part), ink(b, 0), ink(a, 0));
                };
                band(middle - 1, .45f);  // the glow on the rock
                band(5, .8f);            // and the line itself
            }
        }
    }, {State::StaticView::Edge, hands[0] | hands[1] << 4 | gap << 8});
    return kEdgeWidth + gap;
}

void PanelUi::LeanLight(std::size_t side, float strength) {
    // In steps, so a lean that grows does not draw a new picture for every hair's breadth.
    constexpr unsigned kSteps = 6;
    const auto step = 1 + static_cast<unsigned>(std::lround(std::clamp(strength, 0.f, 1.f) * (kSteps - 1)));
    state_->Passive([&](ImDrawList* list) {
        constexpr int kParts = 24;
        const float middle = kLeanHeight * .5f, radius = 210;
        const float part = static_cast<float>(step) / kSteps, reach = .35f + .35f * part;  // radians to either end
        const float way = side ? 1.f : -1.f, centre = kLeanWidth * .5f + way * (28 - radius);
        const auto at = [&](float angle, float out) { return ImVec2{centre + way * (radius + out) * std::cos(angle), middle + (radius + out) * std::sin(angle)}; };
        // Strongest along its middle, and nothing left at the ends or at either border.
        const auto bow = [&](ImU32 colour, float strongest, float half) {
            const auto ink = [&](float along) {
                return (colour & ~IM_COL32_A_MASK) | static_cast<ImU32>(strongest * (1 - along * along)) << IM_COL32_A_SHIFT;
            };
            const ImU32 none = colour & ~IM_COL32_A_MASK;
            const auto white = ImGui::GetFontTexUvWhitePixel();
            for (int i = 0; i < kParts; ++i) {
                const float from = 2.f * static_cast<float>(i) / kParts - 1, to = 2.f * static_cast<float>(i + 1) / kParts - 1;
                for (const float border : {-half, half}) {
                    const auto first = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                    list->PrimReserve(6, 4);
                    for (const int corner : {0, 1, 2, 0, 2, 3}) list->PrimWriteIdx(static_cast<ImDrawIdx>(first + corner));
                    list->PrimWriteVtx(at(from * reach, border), white, none);
                    list->PrimWriteVtx(at(from * reach, 0), white, ink(from));
                    list->PrimWriteVtx(at(to * reach, 0), white, ink(to));
                    list->PrimWriteVtx(at(to * reach, border), white, none);
                }
            }
        };
        bow(IM_COL32(0, 0, 0, 255), 130 + 60 * part, 18 + 6 * part);  // dark behind it, for snow and sky
        bow(kOrange, 150 + 105 * part, 9 + 6 * part);
    }, {State::StaticView::Lean, static_cast<unsigned>(side) << 4 | step});
}

void PanelUi::PhotoCount(unsigned left) {
    left = std::clamp(left, 1u, 9u);
    state_->Passive([&](ImDrawList* list) {
        constexpr float half = kCountSize * .5f, letters = 92;
        const auto number = std::to_string(left);
        const auto size = Measure(state_->medium, letters, number);
        list->AddCircleFilled({half, half}, half - 4, kGlass, 64);
        list->AddCircle({half, half}, half - 8, kCyan, 64, 5);
        Put(list, state_->medium, letters, {half - size.x * .5f, half - size.y * .5f}, kText, number);
    }, {State::StaticView::Count, left});
}

void PanelUi::DarkSign(float light, float breath, bool longer) {
    // In steps, so that a slow breath is a picture now and then and not one for each frame.
    constexpr unsigned kLights = 16, kBreaths = 32;
    const auto step = [](float part, unsigned most) { return static_cast<unsigned>(std::lround(std::clamp(part, 0.f, 1.f) * static_cast<float>(most))); };
    const unsigned lit = step(light, kLights), deep = step(breath, kBreaths);
    state_->Passive([&](ImDrawList* list) {
        constexpr float half = kDarkWidth * .5f, middle = 130;
        constexpr ImU32 warm = IM_COL32(0xf0, 0x9a, 0x62, 255);
        const float up = static_cast<float>(lit) / kLights, open = static_cast<float>(deep) / kBreaths;
        const auto ink = [&](ImU32 colour, float alpha) { return (colour & ~IM_COL32_A_MASK) | static_cast<ImU32>(alpha * up) << IM_COL32_A_SHIFT; };
        // Rings that lose their light faster and faster: laid in light, an even fall would end in a rim that the eye takes for an edge.
        const auto glow = [&](float wide, float high, float strongest) {
            constexpr int kParts = 64, kRings = 14;
            const auto white = ImGui::GetFontTexUvWhitePixel();
            const auto first = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            list->PrimReserve(6 * kParts * kRings, kParts * (kRings + 1));
            for (int ring = 0; ring < kRings; ++ring)
                for (int i = 0; i < kParts; ++i) {
                    const int in = ring * kParts + i, next = ring * kParts + (i + 1) % kParts;
                    for (const int corner : {in, next, next + kParts, in, next + kParts, in + kParts}) list->PrimWriteIdx(static_cast<ImDrawIdx>(first + corner));
                }
            for (int ring = 0; ring <= kRings; ++ring) {
                const float out = static_cast<float>(ring) / kRings, left = 1 - out * out;
                for (int i = 0; i < kParts; ++i) {
                    const float angle = 2 * std::numbers::pi_v<float> * static_cast<float>(i) / kParts;
                    list->PrimWriteVtx({half + wide * out * std::cos(angle), middle + high * out * std::sin(angle)}, white,
                                       ink(warm, strongest * left * left * left * left));
                }
            }
        };
        glow(260 + 180 * open, 55 + 73 * open, 40 + 60 * open);
        glow(300 + 140 * open, 9 + 13 * open, 90 + 90 * open);  // the gap between the lids
        const auto line = [&](ImFont* font, float size, float top, ImU32 colour, const char* text) {
            Put(list, font, size, {half - Measure(font, size, text).x / 2, top}, ink(colour, 235), text);
        };
        line(state_->medium, kMediumSize, 262, kText, state_->T("Coming round", "Voltando a si"));
        line(state_->light, kLightSize, 314, kTextDim, longer ? state_->T("Only a few seconds more", "Só mais alguns segundos")
                                                             : state_->T("The game goes on", "O jogo continua"));
    }, {State::StaticView::Dark, lit << 8 | deep << 1 | (longer ? 1u : 0u)});
}

void PanelUi::Sight() {
    state_->Passive([](ImDrawList* list) {
        const ImVec2 at{32, 32};
        // Keep the original centre and dark keyline. The surrounding ring obscured distant targets.
        list->AddCircleFilled(at, 6, IM_COL32(0, 0, 0, 215));
        list->AddCircleFilled(at, 3, kText);
    }, {State::StaticView::Sight});
}

void PanelUi::Scope(float radius, bool gun, bool hint, bool marks, const core::scope::Marks& marked) {
    constexpr float half = kWheelSize / 2.0f, corner = half * 1.42f;
    const auto circle = static_cast<unsigned>(std::lround(half * std::clamp(radius, .1f, 1.f)));
    State::Layout layout{State::StaticView::Scope, circle, gun, hint, {}, marks};
    layout.marked = marked;
    state_->Passive([&](ImDrawList* list) {
        constexpr ImVec2 at{half, half};
        constexpr ImU32 black = IM_COL32(0, 0, 0, 255);
        const float r = static_cast<float>(circle);
        list->AddCircle(at, (r + corner) / 2, black, 96, corner - r, ImDrawFlags_StrokeCenter);
        if (hint) {
            const auto text = !marks ? state_->T("Any button closes it", "Qualquer botão fecha") :
                              state_->controls.Simple() ? state_->T("The trigger marks. Any other button closes it", "O gatilho marca. Outro botão fecha") :
                              std::string(state_->Name(core::ControlSlot::Fire)) + state_->T(" marks. Any other button closes it", " marca. Outro botão fecha");
            Put(list, state_->light, kLightSize, {half - Measure(state_->light, kLightSize, text).x / 2, half + r + 24}, kTextDim, text);
        }
        // A pin stands with its point on what is marked, and leaves that free.
        for (std::size_t i = 0; i < marked.count; ++i) {
            const ImVec2 to = at + ImVec2{marked.at[i][0] * r, -marked.at[i][1] * r}, top = to - ImVec2{0, 30};
            for (const auto& [wide, colour] : {std::pair{4.f, black}, {0.f, kCyan}}) {
                list->AddTriangleFilled(to + ImVec2{0, wide}, top + ImVec2{-9 - wide, 4}, top + ImVec2{9 + wide, 4}, colour);
                list->AddCircleFilled(top, 11 + wide / 2, colour);
            }
            list->AddCircleFilled(top, 4, black);
        }
        if (!gun) return;
        // The line leaves the middle free, where the target is, and thickens toward the rim.
        for (const auto way : {ImVec2{1, 0}, ImVec2{-1, 0}, ImVec2{0, 1}, ImVec2{0, -1}}) {
            list->AddLine(at + way * 14, at + way * (r * .5f), black, 1.5f);
            list->AddLine(at + way * (r * .5f), at + way * r, black, 4);
        }
        list->AddCircleFilled(at, 3.5f, black);
        list->AddCircleFilled(at, 2, IM_COL32(230, 60, 45, 255));
    }, layout);
}

void PanelUi::GearWheel(const core::GearList& rows, unsigned selected, std::optional<std::array<float, 2>> ray, core::WheelCue cue) {
    State::Layout layout{State::StaticView::Wheel, selected, false, false, rows};
    layout.ray = ray;
    layout.wheel_cue = cue;
    state_->Passive([&](ImDrawList* list) {
        constexpr float half = kWheelSize / 2.0f;
        const ImVec2 centre{half, half};
        const auto label = [&](ImVec2 at, const char* text, ImU32 colour) {
            const auto size = Measure(state_->light, kLightSize, text);
            Put(list, state_->light, kLightSize, at - size / 2, colour, text);
        };
        const auto name = [this](core::Gear kind) {
            switch (kind) {
                case core::Gear::Pistol: return state_->T("Pistol", "Pistola");
                case core::Gear::LongGun: return state_->T("Long gun", "Arma longa");
                case core::Gear::Cord: return state_->T("Combat cord", "Cordão");
                case core::Gear::Grenade: return state_->T("Grenade", "Granada");
                case core::Gear::MechanicalDog: return state_->T("Mechanical dog", "Cão mecânico");
                case core::Gear::Boomerang: return state_->T("Boomerang", "Bumerangue");
                case core::Gear::Cqp: return state_->T("PCC", "CQP");
                case core::Gear::Ladder: return state_->T("Ladder", "Escada");
                case core::Gear::ClimbingAnchor: return state_->T("Anchor", "Âncora");
                case core::Gear::ElectricPile: return state_->T("Electric pile", "Estaca elétrica");
                case core::Gear::DeployableCover: return state_->T("Cover", "Cobertura");
                case core::Gear::DeployableTurret: return state_->T("Turret", "Torreta");
                case core::Gear::Canteen: return state_->T("Canteen", "Cantil");
                default: return state_->T("Firearm", "Arma");
            }
        };
        const auto count = std::min(rows.count, core::GearList::kMax);
        list->AddCircleFilled(centre, half - 4, kGlass, 96);
        list->AddCircle(centre, half - 5, kTealLine, 96, 2);
        // A scale round the rim and a lit middle, as on the map of the game's own terminal.
        for (int i = 0; i < 72; ++i) {
            const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / 36;
            const ImVec2 way{std::sin(angle), -std::cos(angle)};
            list->AddLine(centre + way * (half - (i % 6 ? 14.f : 22.f)), centre + way * (half - 8), i % 6 ? kCyanFaint : kTealLine, 2);
        }
        list->AddCircleFilled(centre, 138, kTealDeep, 72);
        list->AddCircle(centre, 138, kTealLine, 72, 2);
        bool takes = false, stays = false;  // X carries the lit tool, or cannot now
        bool drink = false;                 // the lit item is the canteen, and goes to the mouth next
        using enum core::ControlSlot;
        const auto cap = [&](core::ControlSlot slot) { return std::string(state_->Cap(slot)); };
        const auto accept = cap(GripRight) + state_->T(" or ", " ou ") + cap(Weapon);
        const char* by_hand = state_->controls.Simple() ? state_->T("Right grip or left Y", "Grip direito ou Y esquerdo") : accept.c_str();
        const char* action = state_->T("Reading equipment", "Lendo equipamento");
        if (rows.tab) action = state_->T("No items available", "Nenhum item disponível");
        if (count) action = state_->T("Point or tilt the stick", "Aponte ou use o analógico");
        const bool left = state_->controls.sources[12] == 11;
        if (cue == core::WheelCue::Center) action = left ? state_->T("Release left stick", "Solte o analógico esquerdo") :
                                                         state_->T("Release right stick", "Solte o analógico direito");
        if (cue == core::WheelCue::Point) action = left ? state_->T("Point or tilt left stick", "Aponte ou use o analógico") :
                                                        state_->T("Point or tilt right stick", "Aponte ou use o analógico");
        const bool tools = rows.tab == core::GearTab::Tools;
        const bool projects = rows.tab == core::GearTab::Projects;
        const bool signs = rows.tab == core::GearTab::Signs;
        char title[36]{};
        const char* heading = state_->T("EQUIPMENT", "EQUIPAMENTO");
        if (projects) heading = state_->T("PROJECTS", "PROJETOS");
        else if (rows.tab == core::GearTab::Actions) heading = state_->T("ACTIONS", "AÇÕES");
        else if (signs) heading = SignGroupName(state_->language, rows.group);
        else if (rows.tab) heading = tools ? state_->T("TOOLS", "FERRAMENTAS") : state_->T("WEAPONS", "ARMAS");
        std::snprintf(title, sizeof title, "%s", heading);
        for (unsigned i = 0; i < count; ++i) {
            const auto& row = rows.rows[i];
            const float angle = 2 * std::numbers::pi_v<float> * i / count;
            const ImVec2 at = centre + ImVec2(std::sin(angle), -std::cos(angle)) * 246;
            const bool hot = selected && row.slot == selected;
            const ImVec2 radius{79, 41};
            if (hot) Chosen(list, at - radius, at + radius, kPlate);
            else list->AddRectFilledMultiColor(at - radius, at + radius, kDeep, kDeep, kTealDeep, kTealDeep);
            list->AddRect(at - radius, at + radius, hot ? kCyan : row.equipped ? kTealLine : kCyanFaint, 0, kLine);
            char slot[28];
            // The PCC names the structure chosen in it; a gun tile shows its model, so two long guns differ.
            const bool built = projects || (row.kind == core::Gear::Cqp && row.project_category);
            const auto* project = built ? ProjectName(state_->language, row.project_category) : nullptr;
            const auto* firearm = FirearmTypeName(state_->language, row.firearm_detail);
            const char* title_name = built ? (project ? project : state_->T("Project", "Projeto"))
                                           : (firearm ? firearm : name(row.kind));
            const auto* slot_name = projects ? (row.equipped ? state_->T("Active  %u", "Ativo  %u") : "#%u")
                : row.equipped ? state_->T("Held  %02u", "Na mão  %02u") : state_->T("Slot  %02u", "Pos.  %02u");
            if (!projects && row.weapon && row.kind != core::Gear::Cqp)
                std::snprintf(slot, sizeof slot, row.equipped ? state_->T("#%u  Held", "#%u  Na mão") : "#%u  %02u",
                              static_cast<unsigned>(row.weapon), static_cast<unsigned>(row.slot));
            else std::snprintf(slot, sizeof slot, slot_name, static_cast<unsigned>(projects ? row.weapon : row.slot));
            if (row.kind == core::Gear::Item) title_name = row.text[0] ? row.text.data() : ItemName(state_->language, row.firearm_detail);
            const bool canteen = row.kind == core::Gear::Canteen;
            if (canteen) std::snprintf(slot, sizeof slot, state_->T("Water %u%%", "Água %u%%"), static_cast<unsigned>(row.water));
            const auto does = core::ActionOf(row.slot);
            const bool acts = row.kind == core::Gear::Action && does != core::WheelAction::None;
            if (acts) {
                title_name = ActionName(state_->language, does)[0];
                std::snprintf(slot, sizeof slot, "%s", ActionName(state_->language, does)[1]);
            }
            char number[16];
            if (signs) {
                std::snprintf(number, sizeof number, state_->T("Sign %u", "Placa %u"), static_cast<unsigned>(row.slot));
                title_name = row.text[0] ? row.text.data() : number;
                std::snprintf(slot, sizeof slot, "%s", SignGroupName(state_->language, row.group));
            } else if (row.empty) std::snprintf(slot, sizeof slot, "%s", canteen ? state_->T("Empty", "Vazio") : state_->T("Empty", "Vazia"));
            const auto tile_name = FitPlain(state_->light, kLightSize, title_name, 2 * radius.x - 10);
            label(at - ImVec2(0, 16), tile_name.c_str(), row.empty ? kTextDim : kText);
            label(at + ImVec2(0, 16), FitPlain(state_->light, kLightSize, slot, 2 * radius.x - 10).c_str(), row.empty ? kOrange : hot ? kText : kCyan);
            if (hot && projects) action = row.equipped ? state_->T("Active project", "Projeto ativo") : by_hand;
            else if (hot && signs && row.empty) action = SignRefusalText(state_->language, row.refusal);
            else if (hot && row.empty) action = canteen ? state_->T("No water in it", "Sem água") : state_->T("None left", "Não sobrou nenhuma");
            else if (hot) action = row.equipped ? state_->T("Already held", "Já na mão") : by_hand;
            takes |= hot && tools && row.takes && !row.equipped;
            stays |= hot && tools && !row.takes && !row.equipped && !canteen;
            drink |= hot && canteen && !row.empty;
            if (hot && signs) std::snprintf(title, sizeof title, "%s", FitPlain(state_->light, kLightSize, title_name, 250).c_str());
            else if (hot && acts) std::snprintf(title, sizeof title, "%s", title_name);
            else if (hot && row.kind == core::Gear::Item)
                std::snprintf(title, sizeof title, "%s", FitPlain(state_->light, kLightSize, title_name, 250).c_str());
            else if (hot && row.weapon) std::snprintf(title, sizeof title, "%s #%u", title_name, static_cast<unsigned>(row.weapon));
        }
        if (cue == core::WheelCue::Center || cue == core::WheelCue::Point || cue == core::WheelCue::Confirm)
            label(centre - ImVec2(0, 80), state_->T("3/4   SELECT", "3/4   ESCOLHER"), kCyan);
        label(centre - ImVec2(0, 39), title, kCyan);
        label(centre, action, kText);
        if (takes) label(centre + ImVec2(0, 39), state_->controls.Simple() ? state_->T("Left X: carry in right hand", "X esquerdo: na mão direita") :
                                                    (cap(Interact) + state_->T("  Take in right hand", "  Na mão direita")).c_str(), kCyan);
        else if (drink) label(centre + ImVec2(0, 39), state_->T("Then to your mouth", "Depois, leve à boca"), kCyan);
        else if (stays) label(centre + ImVec2(0, 39), rows.in_hand ? state_->T("Empty both hands first", "Esvazie as mãos antes")
                                                                  : state_->T("Can't carry it now", "Não dá para levar agora"), kTextDim);
        else label(centre + ImVec2(0, 39), state_->T("Lower wrist to exit", "Abaixe o pulso para sair"), kTextDim);
        if (rows.more || rows.page) {
            char page[32];
            // On an item that can be carried X does that, and beside the items it turns the page.
            if (takes) std::snprintf(page, sizeof page, state_->T("Page %u", "Página %u"), rows.page + 1);
            else std::snprintf(page, sizeof page, state_->T("Page %u   %s %s", "Página %u   %s %s"), rows.page + 1,
                               state_->Cap(Interact), rows.more ? state_->T("next", "próxima") : state_->T("first", "primeira"));
            label(centre + ImVec2(0, 77), page, kCyan);
        }
        if (rows.tab) {
            const auto next = core::NextTab(*rows.tab, rows.has_projects);
            const auto* other = next == core::GearTab::Projects ? state_->T("Projects", "Projetos") :
                                next == core::GearTab::Actions ? state_->T("Actions", "Ações") :
                                next == core::GearTab::Weapons ? state_->T("Weapons", "Armas") : state_->T("Tools", "Ferramentas");
            const auto shortcut = cap(Confirm) + "  " + (signs ? SignGroupName(state_->language, rows.next_group) : other);
            label(centre + ImVec2(0, (rows.more || rows.page) ? 103.f : 77.f), shortcut.c_str(), kCyan);
        }
        if (ray) {  // the pointer of the panel, over everything
            const ImVec2 at = centre + ImVec2((*ray)[0], (*ray)[1]) * half;
            list->AddCircle(at, kRingRadius, kShadow, 0, kRingLine + kShadowLine);
            list->AddCircle(at, kRingRadius, kCyan, 0, kRingLine);
            list->AddCircleFilled(at, kDotRadius, kCyan);
        }
    }, layout);
}
