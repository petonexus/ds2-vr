// The drawings of core/art_shapes.h as lines and areas: part of panel_ui.cpp. They need no texture, and are as sharp at any size.

constexpr ImU32 ArtColour(core::ArtShape::Ink ink) {
    return ink == core::ArtShape::Ink::White ? IM_COL32(255, 255, 255, 255) : ink == core::ArtShape::Ink::Amber ? IM_COL32(255, 190, 60, 255) : IM_COL32(12, 22, 34, 255);
}

// `at` is the upper left corner of the square, `size` its side.
void Drawing(ImDrawList* list, const std::vector<core::ArtShape>& shapes, ImVec2 at, float size) {
    using Kind = core::ArtShape::Kind;
    constexpr float kTurn = std::numbers::pi_v<float> / 180;
    const float unit = size / core::kArtUnits;
    for (const auto& shape : shapes) {
        const ImU32 ink = ArtColour(shape.ink);
        const auto to = [&](std::size_t i) { return at + ImVec2(shape.at[i].x, shape.at[i].y) * unit; };
        const float radius = shape.size * unit, wider = shape.wider * unit, thick = shape.thick * unit + 2 * wider;
        const auto dot = [&](ImVec2 middle, float round) { list->AddCircleFilled(middle, round, ink, 0); };
        switch (shape.kind) {
        case Kind::Disc: dot(to(0), radius + wider); break;
        case Kind::Ring: list->AddCircle(to(0), radius, ink, 0, thick); break;
        case Kind::Arc: {
            list->PathArcTo(to(0), radius, shape.from * kTurn, shape.to * kTurn);
            list->PathStroke(ink, thick);
            for (const float end : {shape.from, shape.to}) dot(to(0) + ImVec2(std::cos(end * kTurn), std::sin(end * kTurn)) * radius, thick / 2);
            break;
        }
        case Kind::Line:
            for (std::size_t i = 0; i + 1 < shape.at.size(); ++i) list->AddLine(to(i), to(i + 1), ink, thick);
            for (std::size_t i = 0; i < shape.at.size(); ++i) dot(to(i), thick / 2);
            break;
        case Kind::Poly: {
            const float edge = 2 * (radius + wider);
            for (std::size_t i = 0; i < shape.at.size(); ++i) list->PathLineTo(to(i));
            list->PathFillConcave(ink);
            if (edge <= 0) break;
            for (std::size_t i = 0; i < shape.at.size(); ++i) {
                list->AddLine(to(i), to((i + 1) % shape.at.size()), ink, edge);
                dot(to(i), edge / 2);
            }
            break;
        }
        case Kind::Box: list->AddRectFilled(to(0) - ImVec2(wider, wider), to(1) + ImVec2(wider, wider), ink, radius + wider); break;
        }
    }
}
