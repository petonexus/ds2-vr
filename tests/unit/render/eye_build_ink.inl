// A bright path suspended ahead of a display, then a sign printed on the display itself.
// Their depth and motion both belong to the display. A second, violet stroke is intentional.
double LetterEdge(double x, UINT y) {
    const double leg = 0.19 * std::abs(static_cast<double>(y) - 45.);
    return std::min({std::abs(x + 40), std::abs(x - leg), std::abs(x - 45 + leg)});
}
// On a slanted stroke the cyan of one view falls across a second, fainter stroke
// of the other at the wall disparity. Both are fixed in front of the wall.
// With focal length 128, at 1.28/3 metres a 5 mm step shifts each by a pixel
// relative to the wall. Two visits of the same eye are two pixels apart.
double StrokePosition(double wall, int frame, int side, UINT y) {
    return wall + 200 * EyeAt(frame, side) - .14 * (static_cast<double>(y) - 46.);
}
bool g_highCrossing = false;
Pixel CrossingInk(int frame, int side, UINT x, UINT y) {
    const auto cyan = bench::Bytes(170, 231, 238, 255), violet = bench::Bytes(73, 84, 124, 255);
    const auto background = bench::Bytes(22, 41, 38, 255);
    if (frame >= kFlash) return background;
    const double wall = (EyeAt(frame, side) / g_display + Across(x, kWide)) * (.5 * kWide);
    if (y >= kHigh / 2) {
        // A real moving sign and a momentary flash over a tinted backing.
        if (std::abs(wall - PanelAt(frame)) < 2.2 || (frame == 8 && std::abs(wall - 42) < 1.5)) return cyan;
        return std::abs(wall - 42) < 6 || std::abs(wall - PanelAt(frame) - 5) < 2 ? violet : background;
    }
    const double pos = StrokePosition(wall, frame, side, y);
    // The same geometry with a brighter secondary stroke, on either side
    // of the primary stroke. The plate and flash controls below it are unchanged.
    if (g_highCrossing) {
        if (std::abs(pos) < 2.3) return y < 48 ? bench::Bytes(120, 230, 231, 255) : bench::Bytes(213, 246, 246, 255);
        if (std::abs(std::abs(pos + 100 * g_lean) - 12.8) < 1.8)
            return y < 48 ? bench::Bytes(76, 96, 132, 255) : bench::Bytes(81, 103, 139, 255);
        return background;
    }
    if (std::abs(pos) < 2.3) return cyan;
    if (std::abs(std::abs(pos + 100 * g_lean) - 12.8) < 1.8) return violet;
    return background;
}
// A stroke pulses towards white, with both high channels reaching saturation.
// The plate underneath also has a moving mark, an isolated flash and a change of hue.
bool g_pulsing = false, g_lightBand = false;
Pixel PulseInk(int frame, int side, UINT x, UINT y) {
    // Median colours of the bright stem in the two views of the terminal. The wall and its
    // lighter band are synthetic controls, not a fit to pixels of the game.
    const auto dull = g_lightBand ? bench::Bytes(124, 231, 231, 255) : bench::Bytes(107, 224, 230, 255);
    const auto peak = g_lightBand ? bench::Bytes(221, 248, 250, 255) : bench::Bytes(223, 252, 255, 255);
    const auto back = g_lightBand && y >= 48 && y < kHigh / 2 ? bench::Bytes(44, 60, 62, 255) : bench::Bytes(22, 41, 38, 255);
    if (frame >= kFlash) return back;
    const double u = Across(x, kWide);
    if (y >= kHigh / 2) {
        const double wall = (EyeAt(frame, side) / g_display + u) * (.5 * kWide);
        // The print changes on frame 6. It had only been visible at left.
        // Its old and new colours mimic two partly covered strokes, but no
        // texel ever had the strength of a fully lit one.
        if (std::abs(wall + 55.) < 4.) {
            if (frame < 6 && side) return back;
            return frame < 6 ? bench::Bytes(87, 180, 184, 255) : bench::Bytes(133, 157, 157, 255);
        }
        if (std::abs(wall - 42.) < 2.2) return frame == 7 ? peak : back;
        if (std::abs(wall + 42.) < 2.2) return frame < 7 ? dull : bench::Bytes(242, 150, 43, 255);
        return std::abs(wall - PanelAt(frame)) < 2.2 ? peak : back;
    }
    const double ray = (EyeAt(frame, side) / kLight + u) * (.5 * kWide);
    if (std::abs(ray + 6.) < 1.5) return bench::Bytes(72, 77, 121, 255);
    if (std::abs(ray) < 2.4) return frame == 6 || frame == 7 ? peak : dull;
    return back;
}
// Suspended white strokes with a fainter coloured stroke 21 pixels to either side.
// Their depth and motion belong to the moving plate.
bool g_brightOutline = false;
double ColumnPosition(double wall, int side, UINT y) {
    return wall + (side ? 10.5 : -10.5) - .16 * (static_cast<double>(y) - 46.);
}
Pixel OutlineInk(int frame, int side, UINT x, UINT y) {
    const auto back = bench::Bytes(23, 47, 36, 255);
    if (frame >= kFlash) return back;
    const double wall = (EyeAt(frame, side) / g_display + Across(x, kWide)) * (.5 * kWide);
    const auto cyan = bench::Bytes(120, 230, 231, 255), peak = bench::Bytes(220, 248, 249, 255);
    // The first colour is the median at the displaced light in the older view.
    // The second is the median in a brighter column of that same outline.
    const auto violet = y % (kHigh / 2) < 48 ? bench::Bytes(76, 96, 132, 255) : bench::Bytes(81, 103, 139, 255);
    if (y < kHigh / 2) {
        const double ray = std::abs(ColumnPosition(wall, side, y));
        if (ray < 2.5) return frame == 6 || frame == 7 ? peak : cyan;
        if (std::abs(ray - 21.) < 2.5) return violet;
        return back;
    }
    // Real lights on the plate. A sign over a grey backing emerges in the
    // right eye on frame 6. Another over violet lights up only on frame 7.
    if (std::abs(wall + 43.) < 2.5) return frame < 6 && side ? bench::Bytes(103, 103, 103, 255) : peak;
    if (std::abs(wall - 43.) < 2.5) return frame == 7 ? peak : violet;
    if (std::abs(wall + 28.) < 2.5) return frame < 6 ? bench::Bytes(239, 143, 48, 255) : peak;
    return std::abs(wall - PanelAt(frame)) < 2.5 ? peak : violet;
}
// A conveyor with regular bright bars moves half a pitch per frame.
// The next draw of either eye sees exactly the same colour at a fixed place.
bool g_bars = false;
double BarOffset(double wall, int frame, UINT y) {
    return std::abs(std::remainder(wall - PanelAt(frame) - .12 * y, 10.));
}
Pixel BarInk(int frame, int side, UINT x, UINT y) {
    const double wall = (EyeAt(frame, side) / g_display + Across(x, kWide)) * (.5 * kWide);
    if (BarOffset(wall, frame, y) < 2.5) return bench::Bytes(220, 248, 249, 255);
    if (y < kHigh / 3) return bench::Bytes(76, 96, 132, 255);
    if (y < 2 * kHigh / 3) return bench::Bytes(23, 47, 36, 255);
    return bench::Bytes(103, 103, 103, 255);
}
Pixel LetterInk(int frame, int side, UINT x, UINT y) {
    if (g_bars) return BarInk(frame, side, x, y);
    if (g_brightOutline) return OutlineInk(frame, side, x, y);
    if (g_pulsing) return PulseInk(frame, side, x, y);
    if (g_lean) return CrossingInk(frame, side, x, y);
    const bool printed = y >= kHigh / 2;
    const double distance = printed ? g_display : kLight;
    const double u = (EyeAt(frame, side) / distance + Across(x, kWide)) * (.5 * kWide);
    const double pos = u - (printed ? PanelAt(frame) : 0);
    const auto edge = [&](double p) { return printed ? std::abs(p) : LetterEdge(p, y); };
    if (printed && frame == 8 && std::abs(u - 49) < 1) return bench::Bytes(135, 217, 221, 255);
    if (frame >= kFlash) return bench::Bytes(22, 41, 38, 255);
    if (edge(pos) < 2.2) return bench::Bytes(135, 217, 221, 255);
    if (edge(pos + 6) < 1.5) return bench::Bytes(72, 77, 121, 255);
    return bench::Bytes(22, 41, 38, 255);
}
