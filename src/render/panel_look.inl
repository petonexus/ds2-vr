// What gives the panel the face of the game's own menus: dark glass with a steel-blue rim, a title in strokes of light, a halftone
// under what is chosen, plates that name a button, bars in ticks. Drawn from lines and boxes: no picture of the game's is used.
constexpr ImU32 kDeep = IM_COL32(8, 14, 22, 255);           // the glass of the panel: opaque, or a bright day washes the type out
constexpr ImU32 kRim = IM_COL32(44, 92, 116, 150);          // the light on the edges of the glass
constexpr ImU32 kClear = IM_COL32(44, 92, 116, 0);
constexpr ImU32 kTeal = IM_COL32(24, 78, 94, 255);          // the row, the group or the button that is aimed at
constexpr ImU32 kTealDeep = IM_COL32(12, 40, 52, 255);
constexpr ImU32 kTealLine = IM_COL32(70, 160, 186, 255);
constexpr ImU32 kSteel = IM_COL32(48, 120, 176, 255);       // the tab or the choice that is on
constexpr ImU32 kSteelDeep = IM_COL32(14, 36, 58, 255);
constexpr ImU32 kMesh = IM_COL32(4, 10, 16, 70);            // the lines of the halftone
constexpr ImU32 kPlate = IM_COL32(206, 218, 226, 255);      // the plate under the name of a button
constexpr ImU32 kGlow = IM_COL32(64, 150, 220, 255);        // round the strokes of the title; its strength is given where it is used
constexpr ImU32 kTickOff = IM_COL32(44, 92, 116, 70);       // of a bar, the part that is not reached
constexpr ImU32 kHair = IM_COL32(150, 168, 180, 110);       // the rule under the title and beside the groups

ImU32 Faint(ImU32 color, unsigned alpha) { return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT); }

// A surface of light in fine squares: dark lines over a colour that falls off downward. Lines and not dots, a tenth of the corners.
void Halftone(ImDrawList* list, ImVec2 lo, ImVec2 hi, ImU32 top, ImU32 bottom) {
    constexpr float kCell = 9;
    list->AddRectFilledMultiColor(lo, hi, top, top, bottom, bottom);
    for (float x = lo.x + kCell; x < hi.x - 2; x += kCell) list->AddRectFilled({x, lo.y}, {x + 2, hi.y}, kMesh);
    for (float y = lo.y + kCell; y < hi.y - 2; y += kCell) list->AddRectFilled({lo.x, y}, {hi.x, y + 2}, kMesh);
}

// The game's mark for what is aimed at: teal, darker in the middle, with a lit edge.
void Lit(ImDrawList* list, ImVec2 lo, ImVec2 hi, bool pressed = false) {
    const float mid = (lo.y + hi.y) / 2;
    list->PushClipRect(lo, hi, true);
    Halftone(list, lo, {hi.x, mid}, kTeal, pressed ? kTeal : kTealDeep);
    Halftone(list, {lo.x, mid}, hi, pressed ? kTeal : kTealDeep, kTeal);
    list->PopClipRect();
    list->AddRect(lo + ImVec2(1, 1), hi - ImVec2(1, 1), kTealLine, 0, 2);
}

// What is on: steel blue that brightens down to a line of light at its foot.
void Chosen(ImDrawList* list, ImVec2 lo, ImVec2 hi, ImU32 line) {
    Halftone(list, lo, hi, kSteelDeep, kSteel);
    list->AddRectFilled({lo.x, hi.y - 4}, hi, line);
}

// The glass of the whole panel, or of its strip, the edges lit from outside.
void Pane(ImDrawList* list, ImVec2 lo, ImVec2 hi) {
    constexpr float kReach = 46;
    list->AddRectFilled(lo, hi, kDeep);
    list->AddRectFilledMultiColor(lo, {hi.x, lo.y + kReach}, kRim, kRim, kClear, kClear);
    list->AddRectFilledMultiColor({lo.x, hi.y - kReach}, hi, kClear, kClear, kRim, kRim);
    list->AddRectFilledMultiColor(lo, {lo.x + kReach, hi.y}, kRim, kClear, kClear, kRim);
    list->AddRectFilledMultiColor({hi.x - kReach, lo.y}, hi, kClear, kRim, kRim, kClear);
    list->AddRect(lo + ImVec2(1, 1), hi - ImVec2(1, 1), kTealLine, 0, 2);
}

// Letters of light, for a title: one stroke of even width with round corners, each letter broken once. The first stands taller.
// A letter lies in a box one high, y down; a stroke is a row of corners, rounded by `round`.
struct Stroke {
    int count = 0;
    ImVec2 corners[5];
    float round = 0;
};
struct Letter {
    char name;
    float width;
    Stroke strokes[2];
};
constexpr Letter kLetters[] = {
    {'A', .74f, {{3, {{0, 1}, {.37f, 0}, {.74f, 1}}, .04f}, {2, {{.24f, .68f}, {.46f, .68f}}}}},
    {'E', .54f, {{4, {{.54f, 0}, {0, 0}, {0, 1}, {.54f, 1}}, .10f}, {2, {{.15f, .5f}, {.48f, .5f}}}}},
    {'I', 0, {{2, {{0, .36f}, {0, 1}}}, {2, {{0, 0}, {0, .1f}}}}},
    {'L', .5f, {{3, {{0, 0}, {0, 1}, {.5f, 1}}, .10f}}},
    {'M', .86f, {{5, {{0, 1}, {.08f, 0}, {.43f, .74f}, {.78f, 0}, {.86f, 1}}, .04f}}},
    {'N', .64f, {{4, {{0, 1}, {0, 0}, {.64f, 1}, {.64f, 0}}, .04f}}},
    {'R', .60f, {{5, {{0, 1}, {0, 0}, {.58f, 0}, {.58f, .56f}, {.15f, .56f}}, .26f}, {2, {{.34f, .72f}, {.60f, 1}}}}},
    {'T', .66f, {{2, {{0, 0}, {.66f, 0}}}, {2, {{.33f, .16f}, {.33f, 1}}}}},
    {'V', .72f, {{3, {{0, 0}, {.36f, 1}, {.72f, 0}}, .04f}}},
};

void Path(ImDrawList* list, const Stroke& stroke, ImVec2 at, float size) {
    const auto* p = stroke.corners;
    for (int i = 0; i < stroke.count; ++i) {
        const ImVec2 here = at + p[i] * size;
        if (stroke.round <= 0 || i == 0 || i + 1 == stroke.count) {
            list->PathLineTo(here);
            continue;
        }
        const ImVec2 before = p[i - 1] - p[i], after = p[i + 1] - p[i];
        const float back = std::sqrt(ImLengthSqr(before)), on = std::sqrt(ImLengthSqr(after));
        const float round = std::min({stroke.round, back / 2, on / 2}) * size;
        list->PathLineTo(here + before * (round / back));
        list->PathBezierQuadraticCurveTo(here, here + after * (round / on), 8);
    }
}

// Returns the width. A name with a letter that has no strokes is a mistake of this file, and leaves a gap.
float Neon(ImDrawList* list, ImVec2 at, float size, std::string_view text) {
    constexpr float kSmall = .80f, kAir = .24f;
    float x = 0;
    bool first = true;
    for (const char c : text) {
        if (c == ' ') {
            x += size * .30f;
            first = true;
            continue;
        }
        const auto* letter = std::ranges::find(kLetters, c, &Letter::name);
        const float high = first ? size : size * kSmall;
        first = false;
        if (letter == std::end(kLetters)) continue;
        for (const auto& [color, line] : {std::pair{Faint(kGlow, 7), .46f}, std::pair{Faint(kGlow, 11), .36f}, std::pair{Faint(kGlow, 20), .27f},
                                          std::pair{Faint(kGlow, 46), .18f}, std::pair{kPlate, .092f}}) {
            for (const auto& stroke : letter->strokes) {
                if (!stroke.count) continue;
                const ImVec2 corner = at + ImVec2(x, size - high);
                Path(list, stroke, corner, high);
                list->PathStroke(color, size * line);
                if (color != kPlate) continue;
                for (const auto& end : {stroke.corners[0], stroke.corners[stroke.count - 1]}) list->AddCircleFilled(corner + end * high, size * line / 2, color, 10);
            }
        }
        x += letter->width * high + kAir * size;
    }
    return x - kAir * size;
}

// A small card that stands in the world: glass that lifts to steel at its foot, closed by a line that says at once whether it
// offers something (light) or refuses it (orange).
void Card(ImDrawList* list, ImVec2 size, ImU32 foot = kCyan) {
    constexpr ImU32 kFoot = IM_COL32(18, 52, 80, 250);
    list->AddRectFilledMultiColor({2, 2}, size - ImVec2(2, 2), kGlass, kGlass, kFoot, kFoot);
    list->AddRectFilled({2, size.y - 6}, size - ImVec2(2, 2), foot);
}

// Three dots before the start of a rule, as the game sets them.
void Dots(ImDrawList* list, ImVec2 at) {
    for (const float x : {-8.f, -17.f, -26.f}) list->AddRectFilled(at + ImVec2(x - 2, -2), at + ImVec2(x + 2, 2), kPlate);
}

float PlateWidth(ImFont* font, float size, float high, std::string_view name) { return std::max(high, Measure(font, size, name).x + size * .7f); }

// The name of a button on a light plate, dark letters. Returns the width.
float Plate(ImDrawList* list, ImFont* font, float size, ImVec2 at, float high, std::string_view name) {
    const float wide = PlateWidth(font, size, high, name);
    list->AddRectFilled(at, at + ImVec2(wide, high), kPlate, high * .18f);
    Put(list, font, size, at + ImVec2((wide - Measure(font, size, name).x) / 2, (high - size) / 2), kDeep, name);
    return wide;
}

// Where a value lies in its range, in ticks, as the game shows a battery.
void Gauge(ImDrawList* list, ImVec2 at, float width, float high, float share) {
    constexpr int kTicks = 20;
    constexpr float kGap = 3;
    const float each = (width + kGap) / kTicks;
    const int lit = static_cast<int>(std::lround(std::clamp(share, 0.f, 1.f) * kTicks));
    for (int i = 0; i < kTicks; ++i)
        list->AddRectFilled(at + ImVec2(static_cast<float>(i) * each, 0), at + ImVec2(static_cast<float>(i + 1) * each - kGap, high),
                            i < lit ? kTealLine : kTickOff);
}

// The groups of the settings, each a sign of a few lines about `mid`.
void GroupSign(ImDrawList* list, PanelSign sign, ImVec2 mid, ImU32 ink) {
    constexpr float kLineWide = 3;
    switch (sign) {
    case PanelSign::Flask:
        list->AddLine(mid + ImVec2(-9, -17), mid + ImVec2(9, -17), ink, kLineWide);
        for (const float side : {-1.f, 1.f}) {
            list->AddLine(mid + ImVec2(side * 5, -17), mid + ImVec2(side * 5, -5), ink, kLineWide);
            list->AddLine(mid + ImVec2(side * 5, -5), mid + ImVec2(side * 17, 16), ink, kLineWide);
        }
        list->AddLine(mid + ImVec2(-17, 16), mid + ImVec2(17, 16), ink, kLineWide);
        list->AddLine(mid + ImVec2(-10, 5), mid + ImVec2(10, 5), ink, kLineWide);
        break;
    case PanelSign::View:  // an eye
        list->PathLineTo(mid + ImVec2(-19, 0));
        list->PathBezierQuadraticCurveTo(mid + ImVec2(0, -22), mid + ImVec2(19, 0), 12);
        list->PathBezierQuadraticCurveTo(mid + ImVec2(0, 22), mid + ImVec2(-19, 0), 12);
        list->PathStroke(ink, kLineWide, ImDrawFlags_Closed);
        list->AddCircleFilled(mid, 5, ink, 16);
        break;
    case PanelSign::Body:  // head and shoulders
        list->AddCircle(mid - ImVec2(0, 9), 8, ink, 20, kLineWide);
        list->PathArcTo(mid + ImVec2(0, 19), 16, std::numbers::pi_v<float>, 2 * std::numbers::pi_v<float>, 16);
        list->PathStroke(ink, kLineWide);
        break;
    case PanelSign::Gear:  // a sight
        list->AddCircle(mid, 12, ink, 24, kLineWide);
        for (const ImVec2 way : {ImVec2(1, 0), ImVec2(-1, 0), ImVec2(0, 1), ImVec2(0, -1)}) list->AddLine(mid + way * 7, mid + way * 19, ink, kLineWide);
        break;
    case PanelSign::Picture:  // a screen
        list->AddRect(mid - ImVec2(19, 14), mid + ImVec2(19, 9), ink, 2, kLineWide);
        list->AddLine(mid + ImVec2(-9, 17), mid + ImVec2(9, 17), ink, kLineWide);
        break;
    case PanelSign::Compare:  // one picture in two halves
        list->AddRect(mid - ImVec2(19, 14), mid + ImVec2(19, 14), ink, 2, kLineWide);
        list->AddRectFilled(mid - ImVec2(0, 14), mid + ImVec2(19, 14), ink);
        break;
    case PanelSign::New:  // a spark
        for (int i = 0; i < 8; ++i) {
            const float turn = static_cast<float>(i) * std::numbers::pi_v<float> / 4, far = i % 2 ? 6.f : 19.f;
            list->PathLineTo(mid + ImVec2(std::cos(turn), std::sin(turn)) * far);
        }
        list->PathFillConcave(ink);
        break;
    }
}
