// Included with PanelUi's passive layout and the shared panel fonts.
namespace {

constexpr ImU32 kBlood = IM_COL32(245, 126, 130, 255);
constexpr ImU32 kSpent = IM_COL32(255, 74, 66, 255);
constexpr ImU32 kYellow = IM_COL32(250, 208, 70, 255), kGreen = IM_COL32(116, 226, 138, 255);
constexpr auto kMissingValue = "—";

void WristGlass(ImDrawList* list, ImVec2 size) {
    constexpr ImU32 blue = IM_COL32(12, 34, 54, 250), dark = kGlass;
    list->AddRectFilledMultiColor({0, 0}, size, blue, dark, dark, blue);
    list->AddLine({12, 1}, {size.x - 12, 1}, kCyanLine);
}

// An amount as a bar with notches at every tenth, so that it is read without counting pixels and looks like the game's own.
void WristBar(ImDrawList* list, ImVec2 at, ImVec2 size, float share, ImU32 color) {
    list->AddRectFilled(at, at + size, kCyanFaint);
    if (share > 0) list->AddRectFilled(at, at + ImVec2(size.x * std::min(share, 1.f), size.y), color);
    for (int i = 1; i < 10; ++i) {
        const float x = at.x + size.x * static_cast<float>(i) / 10;
        list->AddRectFilled({x - 1.5f, at.y}, {x + 1.5f, at.y + size.y}, kDeep);
    }
}

ImU32 ConditionColor(core::StaminaState state) {
    using enum core::StaminaState;
    switch (state) {
        case Cold: return IM_COL32(147, 230, 255, 255);
        case Heat: return kOrange;
        case Water: return IM_COL32(142, 191, 255, 255);
        default: return kTextDim;
    }
}

void GaugeIcon(ImDrawList* list, float y, unsigned gauge, ImU32 ink) {
    const ImVec2 p{27, y + 26};
    if (gauge == 0) {
        list->AddTriangle({p.x, p.y - 14}, {p.x - 10, p.y + 2}, {p.x + 10, p.y + 2}, ink, 2);
        list->PathArcTo({p.x, p.y + 2}, 10, 0, 3.141593f, 10);
        list->PathStroke(ink, 2.0f, ImDrawFlags_None);
    } else if (gauge == 1) {
        const ImVec2 bolt[]{{20, p.y + 3}, {30, p.y - 13}, {29, p.y - 3}, {37, p.y - 3}, {24, p.y + 14}, {25, p.y + 3}};
        list->AddPolyline(bolt, 6, ink, 2.0f, ImDrawFlags_Closed);
    } else {
        list->AddLine({p.x, p.y - 13}, {p.x, p.y - 4}, ink, 2);
        list->AddLine({p.x, p.y - 4}, {p.x - 6, p.y + 2}, ink, 2);
        list->AddLine({p.x, p.y - 4}, {p.x + 6, p.y + 2}, ink, 2);
        list->AddEllipse({p.x - 7, p.y + 4}, {6, 10}, ink, .24f, 12, 2);
        list->AddEllipse({p.x + 7, p.y + 4}, {6, 10}, ink, -.24f, 12, 2);
    }
}

// A battery on its side: its shell and its contact. The shell is crossed out while the vehicle stands without power.
void BatteryIcon(ImDrawList* list, float y, bool empty, ImU32 ink) {
    const ImVec2 p{26, y + 26};
    list->AddRect({p.x - 14, p.y - 9}, {p.x + 12, p.y + 9}, ink, 2.f, 2.f);
    list->AddRectFilled({p.x + 13, p.y - 4}, {p.x + 17, p.y + 4}, ink);
    if (empty) list->AddLine({p.x - 12, p.y + 14}, {p.x + 12, p.y - 14}, ink, 3);
    else list->AddRectFilled({p.x - 10, p.y - 5}, {p.x + 1, p.y + 5}, ink);
}

void ConditionIcon(ImDrawList* list, core::StaminaState state, ImVec2 at, ImU32 ink) {
    using enum core::StaminaState;
    if (state == Heat) {
        list->AddCircle(at, 5, ink, 12, 2);
        for (unsigned i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * std::numbers::pi_v<float> / 4;
            const ImVec2 ray{std::cos(a), std::sin(a)};
            list->AddLine(at + ray * 8, at + ray * 11, ink, 2);
        }
    } else if (state == Cold) {
        constexpr ImVec2 axes[]{{0, 10}, {9, 5}, {9, -5}};
        for (const auto axis : axes) list->AddLine(at - axis, at + axis, ink, 2);
    } else if (state == Water) {
        list->PathLineTo(at + ImVec2(0, -11));
        list->PathBezierQuadraticCurveTo(at + ImVec2(14, 6), at + ImVec2(5, 9));
        list->PathBezierQuadraticCurveTo(at + ImVec2(-14, 14), at + ImVec2(-5, -3));
        list->PathStroke(ink, 2.0f, ImDrawFlags_Closed);
    }
}

// Check external mission text for malformed UTF-8 and unsupported glyphs.
bool WristText(ImFont* font, std::string_view text) {
    if (text.empty()) return false;
    for (const char *p = text.data(), *end = p + text.size(); p < end;) {
        unsigned rune{};
        const int size = ImTextCharFromUtf8(&rune, p, end);
        if (size <= 0 || rune < 32 || rune > IM_UNICODE_CODEPOINT_MAX || rune == IM_UNICODE_CODEPOINT_INVALID ||
            !font->IsGlyphInFont(static_cast<ImWchar>(rune))) return false;
        p += size;
    }
    return true;
}

// The largest of `sizes` at which the text fits in its box; the smallest, cut to the width, when none does.
bool WrapWrist(ImDrawList* list, ImFont* font, ImVec2 at, std::string_view label, float width, float height, ImU32 ink,
               std::initializer_list<float> sizes) {
    const float least = *(sizes.end() - 1);
    if (WristText(font, label)) {
        for (const float size : sizes) {
            const auto measured = Measure(font, size, label, width);
            if (measured.x <= width + 1 && measured.y <= height) {
                Put(list, font, size, at, ink, label, width);
                return true;
            }
        }
        // None fits: the smallest size, cut where the box ends, with dots.
        Put(list, font, least, at, ink, Fit(label, height, [&](std::string_view s) { return Measure(font, least, s, width).y; }), width);
        return true;
    }
    Put(list, font, least, at, ink, kMissingValue);
    return false;
}

std::string CargoMass(std::optional<float> kg, core::UiLanguage language) {
    if (!kg || !std::isfinite(*kg) || *kg < 0) return kMissingValue;
    char text[24];
    const auto result = std::to_chars(text, text + sizeof text, *kg, std::chars_format::fixed, 1);
    if (result.ec != std::errc{}) return kMissingValue;
    if (language == core::UiLanguage::Portuguese) std::replace(text, result.ptr, '.', ',');
    return std::string(text, result.ptr);
}

// The way to the goal, ending at `right` with its middle at `y`. Returns the width that it takes, with some air.
float WayToGoal(ImDrawList* list, ImFont* font, float right, float y, const core::GoalArrow& way, core::UiLanguage language) {
    constexpr float size = 44, radius = 36, gap = 16;
    const auto text = way.here ? std::string(core::UiText(language, "Here", "Aqui")) : core::GoalDistance(way.metres, language);
    const bool sign = way.here || way.step;
    const float end = sign ? right - 2 * radius - gap : right;
    const auto measured = Measure(font, size, text);
    Put(list, font, size, {end - measured.x, y - measured.y / 2}, kText, text);
    const ImVec2 at{right - radius, y};
    if (way.here) {
        list->AddCircle(at, radius - 8, kCyan, 32, 5);
        list->AddCircleFilled(at, 9, kCyan);
    } else if (way.step) {
        const float turn = static_cast<float>(*way.step) * 2 * std::numbers::pi_v<float> / core::GoalArrow::kSteps;
        const auto point = [&](float angle, float reach) { return at + ImVec2(std::sin(turn + angle), -std::cos(turn + angle)) * reach; };
        const ImVec2 tip = point(0, radius), notch = point(std::numbers::pi_v<float>, 14);
        list->AddTriangleFilled(tip, point(2.45f, radius), notch, kCyan);
        list->AddTriangleFilled(tip, notch, point(-2.45f, radius), kCyan);
    }
    return right - end + measured.x + 24;
}

}  // namespace

void PanelUi::WristMonitor(core::Vitals levels, bool unstable, unsigned condition_light, core::RideGauge ride,
                           core::SuitBattery suit) {
    State::Layout data{State::StaticView::Monitor};
    data.levels = levels;
    data.ride = ride;
    data.suit = suit;
    data.unstable = unstable;
    data.number = std::min(condition_light, 4u);
    state_->Passive([&](ImDrawList* list) {
        // It lies on the back of the hand, 8 cm across: the game's own symbols, a bar and a large number. Stamina and battery
        // are easily taken for one another, so those lines also have their names.
        auto* medium = state_->medium;
        const auto height = static_cast<float>(MonitorHeight(ride.Visible() + suit.Visible()));
        WristGlass(list, {kMonitorWidth, height});
        constexpr ImU32 ink[]{kBlood, kCyan, kText};
        const unsigned values[]{levels.blood, levels.stamina, levels.breath};
        constexpr float left = 58, width = 190, right = kMonitorWidth - 12.f;
        const auto name = [&](float y, const char* text) { Put(list, medium, 27, {left, y + 9}, kTextDim, FitPlain(medium, 27, text, 150)); };
        const auto charge = [&](float y, unsigned percent, bool empty, ImU32 color) {
            const auto text = std::to_string(percent) + "%";
            BatteryIcon(list, y, empty, color);
            Put(list, medium, 50, {right - Measure(medium, 50, text).x, y + 6}, empty ? color : kText, text);
            WristBar(list, {left, y + 44}, {width, 12}, static_cast<float>(percent) / 100, color);
        };
        for (unsigned i = 0; i < 3; ++i) {
            const float y = 8 + 68 * static_cast<float>(i);
            GaugeIcon(list, y, i, ink[i]);
            const auto value = values[i];
            const auto text = value <= 100 ? std::to_string(value) + "%" : kMissingValue;
            Put(list, medium, 50, {right - Measure(medium, 50, text).x, y + 6}, kText, text);
            WristBar(list, {left, y + 44}, {width, 12}, value <= 100 ? static_cast<float>(value) / 100 : 0, ink[i]);
            if (i != 1) continue;
            if (suit.Visible()) name(y, state_->T("Stamina", "Resistência"));
            if (levels.ceiling >= value && levels.ceiling < 100) {
                const float x = left + width * levels.ceiling / 100;
                list->AddLine({x, y + 40}, {x, y + 60}, kText, 3);
            }
            // The weather in one symbol over the end of the bar, or a dash when it is not known.
            const auto color = ConditionColor(levels.condition);
            const ImVec2 at{left + width - 18, y + 20};
            if (levels.condition == core::StaminaState::Cold || levels.condition == core::StaminaState::Heat ||
                levels.condition == core::StaminaState::Water) {
                const auto glow = (color & ~IM_COL32_A_MASK) | ((8u * data.number) << IM_COL32_A_SHIFT);
                list->AddRectFilledMultiColor({at.x - 56, y}, {left + width + 4, y + 40}, 0, glow, glow, 0);
                ConditionIcon(list, levels.condition, at, color);
            } else if (levels.condition != core::StaminaState::Normal) {
                Put(list, medium, 40, {at.x - Measure(medium, 40, kMissingValue).x / 2, y}, color, kMissingValue);
            }
        }
        float y = 8 + 68 * 3;
        if (suit.Visible()) {
            // The colour of the lights on the suit and of the rings on the gloves at this moment.
            constexpr ImU32 lights[]{kCyan, kYellow, kBlood, kGreen};
            charge(y, suit.percent, !suit.percent, lights[static_cast<unsigned>(suit.light)]);
            name(y, state_->T("Battery", "Bateria"));
            y += 68;
        }
        if (ride.Visible()) {
            // The dashboard's own two marks, 30 and 15 per cent, change the colour. A bolt over the bar while it charges.
            charge(y, ride.percent, ride.empty, ride.empty || ride.percent < 15 ? kBlood : ride.percent < 30 ? kOrange : kCyan);
            if (suit.Visible()) name(y, state_->T("Vehicle", "Veículo"));
            if (ride.charging) {
                const float x = left + 168;
                const ImVec2 bolt[]{{x - 8, y + 25}, {x + 4, y + 3}, {x + 2, y + 17}, {x + 11, y + 17}, {x - 3, y + 38}, {x, y + 25}};
                list->AddPolyline(bolt, 6, kText, 2.5f, ImDrawFlags_Closed);
            }
        }
        // A frame, and not words, tells that the balance is going.
        if (unstable) list->AddRect({1, 1}, {kMonitorWidth - 1.f, height - 1.f}, kOrange, 0.f, 4.f);
    }, data);
}

// The rounds in the magazine, large, and those beside it, over how full the magazine is, which is seen without reading. Red
// near the end. On the wrist of the hand with the gun.
void PanelUi::WristAmmo(const core::AmmoCount& ammo) {
    State::Layout data{State::StaticView::Ammo};
    data.ammo = ammo;
    state_->Passive([&](ImDrawList* list) {
        auto* medium = state_->medium;
        WristGlass(list, {kAmmoWidth, kAmmoHeight});
        const auto loaded = std::to_string(std::min(ammo.loaded, 9999u));
        const auto rest = ammo.reserve ? " / " + std::to_string(std::min(*ammo.reserve, 9999u)) : std::string();
        const float first = Measure(medium, 76, loaded).x, second = rest.empty() ? 0.f : Measure(medium, 42, rest).x;
        const float at = (kAmmoWidth - first - second) / 2;
        Put(list, medium, 76, {at, 1}, ammo.Low() ? kSpent : kText, loaded);
        if (!rest.empty()) Put(list, medium, 42, {at + first, 29}, *ammo.reserve ? kTextDim : kSpent, rest);
        if (ammo.capacity) WristBar(list, {50, 76}, {kAmmoWidth - 100, 8}, static_cast<float>(ammo.loaded) / static_cast<float>(ammo.capacity), ammo.Low() ? kSpent : kCyan);
    }, data);
}

// What the spray mends, in the same place: one box or the load on him, what is left of it, and green with an arrow while it rises.
void PanelUi::WristCase(const core::CaseLeft& left) {
    State::Layout data{State::StaticView::Case};
    data.worn = left;
    state_->Passive([&](ImDrawList* list) {
        auto* medium = state_->medium;
        WristGlass(list, {kAmmoWidth, kAmmoHeight});
        const auto box = [&](ImVec2 at, ImVec2 size) {
            list->AddRect(at, at + size, kText, 2.f, 3.f);
            list->AddLine({at.x + size.x / 2, at.y}, {at.x + size.x / 2, at.y + size.y * .4f}, kText, 3.f);
        };
        if (left.load) box({30, 14}, {24, 22}), box({16, 40}, {24, 22}), box({44, 40}, {24, 22});
        else box({20, 18}, {44, 42});
        if (left.unknown) {
            Put(list, medium, 76, {141, 1}, kText, "--");
            WristBar(list, {50, 76}, {kAmmoWidth - 100, 8}, 0, kCyan);
            return;
        }
        const auto ink = left.rises ? kGreen : left.percent < 30 ? kOrange : kText;
        const auto number = std::to_string(std::min<unsigned>(left.percent, 100));
        const float first = Measure(medium, 76, number).x, second = Measure(medium, 42, "%").x;
        const float at = (kAmmoWidth - first - second) / 2 + 12;
        Put(list, medium, 76, {at, 1}, ink, number);
        Put(list, medium, 42, {at + first, 29}, ink, "%");
        if (left.rises) list->AddTriangleFilled({272, 22}, {286, 48}, {258, 48}, kGreen);
        WristBar(list, {50, 76}, {kAmmoWidth - 100, 8}, static_cast<float>(left.percent) / 100, ink == kText ? kCyan : ink);
    }, data);
}

// Read at 1.2 m. The current objective in two lines at most, then the cargo and the way to the wheels. With the other orders
// too, and in large type, it was too much to have before the eyes.
bool PanelUi::WristOrders(std::string_view objective, const core::WristCargo& cargo, bool shortcuts, const core::GoalArrow& way, core::WheelCue cue) {
    State::Layout data{State::StaticView::Orders};
    data.wheel_cue = cue;
    if (objective.size() < data.goal.size()) std::copy(objective.begin(), objective.end(), data.goal.begin());
    data.cargo = cargo;
    data.shortcuts = shortcuts;
    data.way = way;
    state_->Passive([&](ImDrawList* list) {
        auto* regular = state_->regular;
        auto* medium = state_->medium;
        constexpr float left = 28, width = kOrdersWidth - 2 * left;
        WristGlass(list, {kOrdersWidth, static_cast<float>(shortcuts ? kOrdersHeight : kEarOrdersHeight)});
        // The box holds two lines of either size and never three. A longer text is cut with dots.
        state_->goal_fits = WrapWrist(list, medium, {left, 14}, data.goal.data(), width, 68, kText, {33.f, 30.f});
        state_->wrist_detail_copy = {.actions = state_->goal_fits ? 1u : 0u};
        const auto piece = [&](std::size_t i) { return cargo.pieces[i] ? std::to_string(*cargo.pieces[i]) : std::string(kMissingValue); };
        const auto language = state_->language;
        const std::string pieces = std::string(state_->T("Pack ", "Mochila ")) + piece(0) + "   " + state_->T("L ", "E ") + piece(1) +
                                   "   " + state_->T("R ", "D ") + piece(2);
        const auto mass = CargoMass(cargo.weight, language), limit = CargoMass(cargo.capacity, language);
        ImU32 ink = kCyan;
        std::string warning;
        const auto gauge = mass != kMissingValue && limit != kMissingValue ? cargo.Gauge() : std::nullopt;
        if (gauge == core::WeightGaugeState::Warning) {
            ink = kYellow;
            warning = state_->T("Caution", "Atenção");
        } else if (gauge == core::WeightGaugeState::Over) {
            ink = kSpent;
            warning = state_->T("Critical", "Crítico");
        }
        Rule(list, {left, 0}, width, 92, kCyanLine);
        const float room = way.shown ? width - WayToGoal(list, medium, left + width, 139, way, language) : width;
        Put(list, regular, 34, {left, 98}, kText, FitPlain(regular, 34, pieces, room));
        const auto kilos = mass + " / " + limit + " kg";
        // At capacity the native gauge is already critical. Add the excess only if it
        // rounds to a positive amount and leaves the full reading and direction intact.
        if (gauge == core::WeightGaugeState::Over && *cargo.weight > *cargo.capacity) {
            const auto extra = CargoMass(*cargo.weight - *cargo.capacity, language);
            if (extra != kMissingValue && extra != CargoMass(0.f, language)) {
                auto full = warning + "  +" + extra + " kg";
                if (Measure(medium, 34, kilos).x + 20 + Measure(medium, 34, full).x <= room)
                    warning = std::move(full);
            }
        }
        const float reserve = warning.empty() ? 0.f : Measure(medium, 34, warning).x + 20;
        const auto weight = FitPlain(medium, 34, kilos, room - reserve);
        Put(list, medium, 34, {left, 140}, ink, weight);
        if (!warning.empty()) Put(list, medium, 34, {left + Measure(medium, 34, weight).x + 20, 140}, ink, warning);
        if (shortcuts) {
            Rule(list, {left, 0}, width, 190, kCyanFaint);
            const bool swapped = state_->controls.sources[12] == 11;
            if (cue == core::WheelCue::Release) {
                const auto hint = swapped ? state_->T("2/4   Release Grips and triggers. Center the left stick.",
                                                      "2/4   Solte os Grips e gatilhos. Centralize o analógico esquerdo.") :
                                            state_->T("2/4   Release Grips and triggers. Center the right stick.",
                                                      "2/4   Solte os Grips e gatilhos. Centralize o analógico direito.");
                Put(list, medium, 30, {left, 197}, kCyan, hint);
                return;
            }
            if (cue == core::WheelCue::Directions || cue == core::WheelCue::DirectionsPage) {
                Put(list, medium, 30, {left, 197}, kCyan, swapped ? state_->T("2/4   Left stick", "2/4   Analógico esquerdo") :
                                                                   state_->T("2/4   Right stick", "2/4   Analógico direito"));
                const auto arrow = [&](float x, ImVec2 axis, const char* text) {
                    const ImVec2 mid{x, 212}, side{-axis.y, axis.x};
                    list->AddLine(mid - axis * 11, mid + axis * 3, kCyan, 4);
                    list->AddTriangleFilled(mid + axis * 12, mid - axis + side * 9, mid - axis - side * 9, kCyan);
                    Put(list, medium, 30, {x + 20, 197}, kText, text);
                };
                arrow(317, {0, -1}, state_->T("Weapons", "Armas"));
                arrow(468, {0, 1}, state_->T("Tools", "Ferramentas"));
                arrow(663, {1, 0}, cue == core::WheelCue::DirectionsPage ? state_->T("Page", "Página") : state_->T("Actions", "Ações"));
                return;
            }
            const auto* hint = swapped ? state_->T("Left stick   Up Weapons   Down Tools   Right Actions", "Analógico esquerdo   Cima Armas   Baixo Ferramentas   Direita Ações") :
                                         state_->T("Right stick: Up Weapons   Down Tools   Right Actions", "Cima Armas   Baixo Ferramentas   Direita Ações");
            Put(list, medium, 30, {left, 197}, kText, FitPlain(medium, 30, hint, width));
        }
    }, data);
    return state_->goal_fits;
}

// A direction even without a known goal. The arrow has exactly the watch's meaning.
unsigned PanelUi::RideCompass(unsigned heading, const core::GoalArrow& way) {
    State::Layout data{State::StaticView::Compass};
    data.number = heading;
    data.way = way;
    // Keep the bearing in place while the goal is read. The unused half stays transparent.
    constexpr unsigned width = 576;
    state_->Passive([&](ImDrawList* list) {
        const char* en[]{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        const char* pt[]{"N", "NE", "L", "SE", "S", "SO", "O", "NO"};
        const auto index = (heading + 22) / 45 % 8;
        const char* direction = state_->T(en[index], pt[index]);
        auto* font = state_->medium;
        WristGlass(list, {way.shown ? static_cast<float>(width) : width * .5f, kCompassHeight});
        Put(list, font, 56, {66 - Measure(font, 56, direction).x / 2, 22}, kCyan, direction);
        char degrees[16]{};
        std::snprintf(degrees, sizeof degrees, "%03u°", heading);
        Put(list, font, 56, {191 - Measure(font, 56, degrees).x / 2, 22}, kText, degrees);
        if (way.shown) {
            list->AddLine({278, 15}, {278, 85}, kCyanLine, 2);
            WayToGoal(list, font, 556, 50, way, state_->language);
        }
    }, data);
    return width;
}

WristDetailCopy PanelUi::wrist_detail_copy() const { return state_->wrist_detail_copy; }
