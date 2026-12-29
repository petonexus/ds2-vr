// A first head turn after three stationary draws. Both eyes share one pose
// but only the newly drawn eye has travelled since its previous exposure.
int g_turnSign = 0, g_turnFrame = 0;
// Score the central 256 by 192 at native density. Add a margin on each side
// only for the much larger disparity of the quarter-distance case.
enum class TurnWindow { Small, Quarter, Letters, Lone, Bars, Edge };
TurnWindow g_turnWindow = TurnWindow::Small;
bool SideStep() { return g_turnWindow == TurnWindow::Bars || g_turnWindow == TurnWindow::Edge; }
UINT TurnColumns() { return g_turnWindow == TurnWindow::Quarter || SideStep() ? 3u : 1u; }
constexpr double kTurnPitch = .01536;  // metres on the wall
struct TurnLens {
    double fx, fy, cx, cy, ipd, wall, gap, angle0, angle1, x0, x1;
};
TurnLens WideLens() {
    if (SideStep())
        return {896, 896, 0, 0, .064, 1.28, 134.4, 0, 0, 0, .0128};
    if (g_turnWindow == TurnWindow::Quarter)
        return {896, 896, 0, 0, .064, 1.28, 134.4, 0, .023143066, 0, .005311};
    // Headset photos are 1792 by 2016. Remove the offset of the principal
    // points before converting screen disparity to a distance on the wall.
    constexpr double degree = .017453292519943295;
    const double l = std::tan(54 * degree), r = std::tan(40 * degree);
    const double fx = 1792 / (l + r), fy = 2016 / (std::tan(44 * degree) + std::tan(55 * degree));
    const double ipd = .063, wall = fx * ipd / (471 - (l - r) * fx);
    // Three pixels of motion against the wall from a 6.105 mm step.
    const double gap = g_turnWindow == TurnWindow::Lone ? 3 * ipd / .006105 : 21.;
    return {fx, fy, 1156 - 896, fy * std::tan(44 * degree) - 683, ipd, wall, gap,
            -.683 * degree, .842 * degree, -.002738, .003367};
}
render::BuildEye WindowEye(int frame, int side) {
    const auto w = WideLens();
    const bool after = frame >= g_turnFrame;
    const double a = g_turnSign * (after ? w.angle1 : w.angle0), c = std::cos(a), s = std::sin(a);
    const double before = g_turnWindow == TurnWindow::Bars ? .00256 * (frame + 1 - g_turnFrame) : w.x0;
    const double arm = (side ? .5 : -.5) * w.ipd, origin = g_turnSign * (after ? w.x1 : before);
    const std::array<float, 4> span{static_cast<float>((w.cx - 128 * TurnColumns()) / w.fx), static_cast<float>((w.cx + 128 * TurnColumns()) / w.fx),
                                    static_cast<float>((w.cy - 96) / w.fy), static_cast<float>((w.cy + 96) / w.fy)};
    return {span, span, {c, 0, -s}, {0, 1, 0}, {-s, 0, -c}, {origin + arm * c, 0, -arm * s}, kNear};
}
render::BuildEye TurnEye(int frame, int side) {
    if (g_turnWindow != TurnWindow::Small) return WindowEye(frame, side);
    const double sign = frame >= g_turnFrame ? g_turnSign : 0;
    const double yaw = sign * .023143066, c = std::cos(yaw), s = std::sin(yaw), arm = side ? .032 : -.032;
    return {kSpans, kSpans, {c, 0, -s}, {0, 1, 0}, {-s, 0, -c}, {sign * .005311 + arm * c, 0, -arm * s}, kNear};
}
Point TurnSurface(const render::BuildEye& eye, double u, double v) {
    if (g_turnWindow != TurnWindow::Small) {
        const auto w = WideLens();
        u = (128 * u * TurnColumns() + w.cx) / w.fx;
        v = (128 * v + w.cy) / w.fy;
    }
    const double depth = (g_display + eye.position[2]) / -(eye.forward[2] + u * eye.right[2]);
    return {false, false, eye.position[0] + depth * (eye.forward[0] + u * eye.right[0]), v * depth, depth};
}
std::array<double, 2> TurnBefore(const Point& at, int frame, int before, int side) {
    const auto eye = TurnEye(before, side);
    if (g_turnWindow != TurnWindow::Small) {
        const auto w = WideLens();
        const double shift = SideStep() ? 0. : PanelAt(frame) - PanelAt(before);
        const double x = at.x - shift * w.wall / w.fx - eye.position[0];
        const double z = -w.wall - eye.position[2], depth = eye.forward[0] * x + eye.forward[2] * z;
        return {.5 + (w.fx * (eye.right[0] * x + eye.right[2] * z) / depth - w.cx) / (kWide * TurnColumns()),
                .5 - (w.fy * at.y / depth - w.cy) / kHigh};
    }
    const double x = at.x - (PanelAt(frame) - PanelAt(before)) * g_display / 128 - eye.position[0];
    const double z = -g_display - eye.position[2];
    const double depth = eye.forward[0] * x + eye.forward[2] * z;
    return {.5 + .5 * (eye.right[0] * x + eye.right[2] * z) / depth, .5 - .5 * at.y / (depth * kUp)};
}
// Project the ray through the same wall point to a quarter of the distance.
// A 64 mm eye separation gives 19.2 pixels of disparity against this wall.
double TurnStroke(const render::BuildEye& eye, const Point& at) {
    const double z = g_display * .25, scale = (z + eye.position[2]) / (g_display + eye.position[2]);
    return (eye.position[0] + (at.x - eye.position[0] + .16 * at.y) * scale) * 128 / z;
}
// Light and wall are independent planes. Trace each camera through the same
// world point on the wall to the luminous plane to get the expected colour.
double WindowRay(const render::BuildEye& eye, const Point& at, const TurnLens& w) {
    const double z = 1 / (1 / w.wall + w.gap / (w.fx * w.ipd));
    const double ratio = (z + eye.position[2]) / (w.wall + eye.position[2]);
    const double x = eye.position[0] + (at.x - eye.position[0]) * ratio;
    // Set the sloping stroke across the edge of the previous detail map.
    const double u = x * w.fx / z - w.cx;
    return (g_turnWindow == TurnWindow::Edge ? g_turnSign * u - 230 : u) + .16 * (at.y * ratio * w.fy / z - w.cy);
}
double WindowRadius(UINT y) {
    if (g_turnWindow == TurnWindow::Edge) return 9.8;
    if (g_turnWindow == TurnWindow::Quarter) return y < 48 ? 9.8 : 23.8;
    return y < 48 ? 2.55 : 3.4;
}
Pixel WindowInk(int frame, int side, const Point& at, UINT y) {
    const auto w = WideLens();
    const auto bright = bench::Bytes(213, 246, 246, 255), violet = bench::Bytes(76, 96, 132, 255);
    if (g_turnWindow == TurnWindow::Bars) return std::abs(std::remainder(at.x, kTurnPitch)) < .25 * kTurnPitch ? violet : bright;
    const auto dark = bench::Bytes(23, 47, 36, 255);
    if (y < kHigh / 2) {
        const double ray = std::abs(WindowRay(WindowEye(frame, side), at, w)), radius = WindowRadius(y);
        if (g_turnWindow == TurnWindow::Lone) return ray < 1.4 ? bright : dark;
        if (ray < radius) return bright;
        if (std::abs(ray - w.gap) < radius) return violet;
        return dark;
    }
    const double wall = at.x * w.fx / w.wall - w.cx + .16 * y, radius = y < 144 ? 4. : .95;
    if (g_turnWindow == TurnWindow::Lone) {
        if (std::abs(wall + 27) < 4) return frame >= g_turnFrame ? bright : dark;
        if (std::abs(wall - 27) < 4) return frame >= g_turnFrame ? dark : bright;
        return dark;
    }
    if (std::abs(wall + 27) < 6) return frame >= g_turnFrame || std::abs(wall + 27) >= radius ? bright : violet;
    if (std::abs(wall - 27) < 6) return frame >= g_turnFrame || std::abs(wall - 27) >= radius ? violet : bright;
    return dark;
}
Pixel TurnInk(int frame, int side, double u, double v, UINT y) {
    const auto eye = TurnEye(frame, side);
    const auto at = TurnSurface(eye, u, v);
    if (g_turnWindow != TurnWindow::Small) return WindowInk(frame, side, at, y);
    const auto bright = bench::Bytes(213, 246, 246, 255), violet = bench::Bytes(76, 96, 132, 255);
    const auto dark = bench::Bytes(23, 47, 36, 255);
    if (y < kHigh / 2) {
        const double ray = std::abs(TurnStroke(eye, at));
        if (ray < (y < 48 ? 1.4 : 3.4)) return bright;
        if (std::abs(ray - 19.2) < (y < 48 ? 3.4 : 1.4)) return violet;
        return dark;
    }
    // Two real changes on the wall. A light switches on and the other
    // turns off. Include a narrow slit with the new colour just beside it
    // in the previous exposure. An independent search could find it there.
    const double wall = at.x * 128 / g_display + .16 * y;
    const double radius = y < 144 ? 4. : .95;
    if (std::abs(wall + 27) < 6) return frame >= g_turnFrame || std::abs(wall + 27) >= radius ? bright : violet;
    if (std::abs(wall - 27) < 6) return frame >= g_turnFrame || std::abs(wall - 27) >= radius ? violet : bright;
    return dark;
}
