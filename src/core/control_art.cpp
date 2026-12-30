#include "core/control_art.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <numbers>

#include "core/art_shapes.h"
#include "core/control_map.h"

namespace core {
namespace {

using Kind = ArtShape::Kind;

struct Text {
    std::string_view name, art;  // art_shapes.h says how a picture is written down
    std::string_view held{};     // for a hold, where a ring around the whole would leave the parts too small to read
};

constexpr Text kArt[] = {
    {"None", "w ring 48 48 34 8; w line 8 26:70 70:26"},
    {"A", "use button 1 0 0; say A 1.18 48 48 8.5"},
    {"B", "use button 1 0 0; say B 1.18 48 48 8.5"},
    {"X", "use button 1 0 0; say X 1.18 48 48 8.5"},
    {"Y", "use button 1 0 0; say Y 1.18 48 48 8.5"},
    {"AHand", "use cap 1 0 0; say A .95 38 37 9; over palm .52 23 22"},
    // In the headset the hand of the held one, a ring around both, was 12 pixels high, and he saw the X alone (25 December 2026, 33:50).
    {"XHand", "w disc 27 64 24; say X .72 27 64 7.5; use point .7 22 -10",
     "w ring 29 62 25.5 4; w disc 29 62 20; say X .62 29 62 7; use point .7 23 -9"},
    {"BFist", "use cap 1 0 0; say B .95 38 37 9; over fist .52 23 22"},
    {"BMagazine", "use cap 1 0 0; say B .95 37 37 9; over magazine .56 23 21"},
    {"LowerRight", "use two 1 0 0; say R .9 37 48 9.5; w disc 83 26 6; y disc 80 68 13"},
    {"UpperRight", "use two 1 0 0; say R .9 37 48 9.5; y disc 80 28 13; w disc 83 70 6"},
    {"LowerLeft", "flip two 1 0 0; say L .9 60 48 9.5; w disc 13 26 6; y disc 16 68 13"},
    {"UpperLeft", "flip two 1 0 0; say L .9 60 48 9.5; y disc 16 28 13; w disc 13 70 6"},
    {"LeftTrigger", "use trigger 1 0 0; say L .85 55 36 11"},
    {"RightTrigger", "flip trigger 1 0 0; say R .85 41 36 11"},
    {"LeftGrip", "use grip 1 0 0; say L .85 55 36 11"},
    {"RightGrip", "flip grip 1 0 0; say R .85 41 36 11"},
    {"LeftClick", "use click 1 0 0; say L .8 49 56 10.5"},
    {"RightClick", "use click 1 0 0; say R .8 48 56 10.5"},
    {"BothClicks", "w disc 26 62 20; w disc 70 62 20; y line 9 48:8 48:24; y poly 2.5 32:22 64:22 48:38; say L .56 27 62 12; say R .56 70 62 12"},
    {"LeftUp", "w disc 48 55 28; y poly 3 31:23 65:23 48:6; say L .8 49 55 10.5"},
    {"LeftDown", "w disc 48 41 28; y poly 3 31:73 65:73 48:90; say L .8 49 41 10.5"},
    {"LeftLeft", "w disc 55 48 28; y poly 3 23:31 23:65 6:48; say L .8 56 48 10.5"},
    {"LeftRight", "w disc 41 48 28; y poly 3 73:31 73:65 90:48; say L .8 42 48 10.5"},
    {"RightDown", "w disc 48 41 28; y poly 3 31:73 65:73 48:90; say R .8 48 41 10.5"},
    {"Menu", "use button 1 0 0; d line 8 28:33 68:33; d line 8 28:48 68:48; d line 8 28:63 68:63"},
    {"EarUp", "use ear 1 -4 -4; use way 1 0 0; y poly 2 53:80 83:80 68:53"},
    {"EarDown", "use ear 1 -4 -4; use way 1 0 0; y poly 2 53:58 83:58 68:85"},
    {"EarLeft", "use ear 1 -4 -4; use way 1 0 0; y poly 2 79:54 79:84 52:69"},
    {"EarRight", "use ear 1 -4 -4; use way 1 0 0; y poly 2 57:54 57:84 84:69"},
    {"Scan", "use ear 1 0 0; y arc 71 37 19 5 -115 -62; y arc 71 37 19 5 -28 28"},
    {"Breath", "w disc 48 32 24; w poly 7 17:90 25:78 38:71 58:71 71:78 79:90; d disc 48 50 16; y disc 48 50 11.5; d line 18 52:60 67:88; y line 10 51:58 65:86"},
    {"WatchFinger", "use arm 1 0 0; d line 20 38:56 60:30; y line 11 38:54 60:30; y box 54 6 90 38 12"},
    {"Wheel", "use arm 1 0 0; w arc 50 29 21 9 -80 -10; w arc 50 29 21 9 10 80; w arc 50 29 21 9 100 170; w arc 50 29 21 9 190 260; y disc 50 29 7"},
    {"ThumbUp", "use thumb 1 0 0"},
    {"MenuLeftClick", "use click .78 -22 2; say L .6 26 56 12; w disc 70 56 21; d line 5 60:46 80:46; d line 5 60:56 80:56; d line 5 60:66 80:66"},
    {"MenuRightClick", "w disc 26 56 21; d line 5 16:46 36:46; d line 5 16:56 36:56; d line 5 16:66 36:66; use click .78 22 2; say R .6 70 56 12"},
    {"RightUp", "w disc 48 55 28; y poly 3 31:23 65:23 48:6; say R .8 48 55 10.5"},
    {"RightLeft", "w disc 55 48 28; y poly 3 23:31 23:65 6:48; say R .8 55 48 10.5"},
    {"RightRight", "w disc 41 48 28; y poly 3 73:31 73:65 90:48; say R .8 41 48 10.5"},
    {"IndexLeftA", "w disc 58 48 32; say A .89 58 48 9; y box 4 26 32 70 6; say L .56 18 48 10"},
    {"IndexLeftB", "w disc 58 48 32; say B .89 58 48 9; y box 4 26 32 70 6; say L .56 18 48 10"},
    {"IndexRightA", "w disc 38 48 32; say A .89 38 48 9; y box 64 26 92 70 6; say R .56 78 48 10"},
    {"IndexRightB", "w disc 38 48 32; say B .89 38 48 9; y box 64 26 92 70 6; say R .56 78 48 10"},
    {"LeftPad", "w box 26 6 70 90 22; say L .78 48 56 10; y disc 48 19 10"},
    {"RightPad", "w box 26 6 70 90 22; say R .78 48 56 10; y disc 48 19 10"},
    {"TwoButtons", "w disc 23 48 21; w disc 73 48 21; d disc 48 48 16; y line 8 35:48 61:48; y line 8 48:35 48:61"},
};
static_assert(std::size(kArt) == static_cast<std::size_t>(ControlArt::Count));

constexpr float kRim = 4.5f, kFar = std::numeric_limits<float>::max();

struct Ink {
    float red, green, blue;
};
constexpr Ink kDark{12, 22, 34};
constexpr Ink InkOf(ArtShape::Ink ink) {
    return ink == ArtShape::Ink::White ? Ink{255, 255, 255} : ink == ArtShape::Ink::Amber ? Ink{255, 190, 60} : kDark;
}

float Segment(ArtPoint p, ArtPoint a, ArtPoint b) {
    const float dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    const float along = length > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.f, 1.f) : 0.f;
    return std::hypot(p.x - a.x - along * dx, p.y - a.y - along * dy);
}

// How far a point is from the edge of a shape: less than nothing inside.
float Distance(const ArtShape& shape, ArtPoint p) {
    const auto& at = shape.at;
    switch (shape.kind) {
    case Kind::Disc: return std::hypot(p.x - at[0].x, p.y - at[0].y) - shape.size;
    case Kind::Ring: return std::abs(std::hypot(p.x - at[0].x, p.y - at[0].y) - shape.size) - shape.thick / 2;
    case Kind::Arc: {
        constexpr float kTurn = std::numbers::pi_v<float> / 180;
        const float middle = (shape.from + shape.to) / 2 * kTurn, half = (shape.to - shape.from) / 2 * kTurn;
        const float dx = p.x - at[0].x, dy = p.y - at[0].y;
        const float along = dx * std::cos(middle) + dy * std::sin(middle), beside = std::abs(dy * std::cos(middle) - dx * std::sin(middle));
        const float away = std::atan2(beside, along) <= half ? std::abs(std::hypot(along, beside) - shape.size)
                                                             : std::hypot(along - shape.size * std::cos(half), beside - shape.size * std::sin(half));
        return away - shape.thick / 2;
    }
    case Kind::Line: {
        float away = kFar;
        for (std::size_t i = 0; i + 1 < at.size(); ++i) away = std::min(away, Segment(p, at[i], at[i + 1]));
        return away - shape.thick / 2;
    }
    case Kind::Poly: {
        float away = kFar;
        bool inside = false;
        for (std::size_t i = 0; i < at.size(); ++i) {
            const auto a = at[i], b = at[(i + 1) % at.size()];
            away = std::min(away, Segment(p, a, b));
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
        }
        return (inside ? -away : away) - shape.size;
    }
    case Kind::Box: {
        const float x = std::abs(p.x - (at[0].x + at[1].x) / 2) - (at[1].x - at[0].x) / 2 + shape.size;
        const float y = std::abs(p.y - (at[0].y + at[1].y) / 2) - (at[1].y - at[0].y) / 2 + shape.size;
        return std::hypot(std::max(x, 0.f), std::max(y, 0.f)) + std::min(std::max(x, y), 0.f) - shape.size;
    }
    }
    return kFar;
}

class Canvas {
public:
    explicit Canvas(int size) : size_(size), pixels_(static_cast<std::size_t>(size) * size) {}

    void Draw(const std::vector<ArtShape>& shapes) {
        for (const auto& shape : shapes) Lay(shape, InkOf(shape.ink), shape.wider);
    }
    // The dark edge around everything that is not dark itself.
    void Rim(const std::vector<ArtShape>& shapes) {
        for (const auto& shape : shapes)
            if (shape.ink != ArtShape::Ink::Dark) Lay(shape, kDark, kRim);
    }

    std::vector<std::uint8_t> Bytes() const {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(pixels_.size() * 4);
        const auto byte = [](float value) { return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.f, 255.f))); };
        for (const auto& it : pixels_)
            for (const float value : {it.ink.red, it.ink.green, it.ink.blue, it.alpha * 255}) bytes.push_back(byte(value));
        return bytes;
    }

private:
    // What nothing covers is dark too, so that no bright edge comes from between two pixels.
    struct Pixel {
        Ink ink = kDark;
        float alpha = 0;
    };

    // Only the blocks that the shape comes near are looked at pixel by pixel: this runs on the game's thread of the interface.
    void Lay(const ArtShape& shape, Ink ink, float wider) {
        constexpr int kBlock = 8;
        const float unit = kArtUnits / size_;
        const auto away = [&](float column, float row) { return Distance(shape, {column * unit, row * unit}) - wider; };
        for (int top = 0; top < size_; top += kBlock) {
            for (int left = 0; left < size_; left += kBlock) {
                if (away(left + kBlock / 2.f, top + kBlock / 2.f) > (kBlock * .71f + 1) * unit) continue;
                for (int row = top; row < std::min(top + kBlock, size_); ++row) {
                    for (int column = left; column < std::min(left + kBlock, size_); ++column) {
                        const float cover = std::clamp(.5f - away(column + .5f, row + .5f) / unit, 0.f, 1.f);
                        if (cover > 0) Cover(pixels_[static_cast<std::size_t>(row) * size_ + column], ink, cover);
                    }
                }
            }
        }
    }

    static void Cover(Pixel& under, Ink ink, float cover) {
        const float all = cover + under.alpha * (1 - cover), keep = under.alpha * (1 - cover);
        const auto mix = [&](float over, float below) { return (over * cover + below * keep) / all; };
        under = {{mix(ink.red, under.ink.red), mix(ink.green, under.ink.green), mix(ink.blue, under.ink.blue)}, all};
    }

    int size_;
    std::vector<Pixel> pixels_;
};

}  // namespace

std::string_view ControlText(ControlArt art) {
    const auto place = static_cast<std::size_t>(art);
    return place < std::size(kArt) ? kArt[place].art : std::string_view{};
}

ControlArt ControlNamed(std::string_view name) {
    const auto at = std::ranges::find(kArt, name, &Text::name);
    return at == std::end(kArt) ? ControlArt::None : static_cast<ControlArt>(at - std::begin(kArt));
}

std::string_view ControlName(ControlArt art) {
    const auto place = static_cast<std::size_t>(art);
    return place < std::size(kArt) ? kArt[place].name : std::string_view{};
}

const char* ControlLabel(const ControlMap& map, ControlSlot slot, UiLanguage language, bool compact) {
    struct Label { const char *cap, *english, *portuguese; };
    static constexpr Label touch[]{
        {"Menu", "left Menu", "Menu esquerdo"}, {"L3", "L3", "L3"}, {"R3", "R3", "R3"},
        {"A", "right A", "A direito"}, {"B", "right B", "B direito"}, {"X", "left X", "X esquerdo"}, {"Y", "left Y", "Y esquerdo"},
        {"LT", "left trigger", "gatilho esquerdo"}, {"RT", "right trigger", "gatilho direito"},
        {"L Grip", "left Grip", "Grip esquerdo"}, {"R Grip", "right Grip", "Grip direito"},
        {"L", "left stick", "analógico esquerdo"}, {"R", "right stick", "analógico direito"}
    };
    static constexpr Label index[]{
        {"L Pad", "left trackpad", "trackpad esquerdo"}, {"R Pad", "right trackpad", "trackpad direito"},
        {"R-A", "right A", "A direito"}, {"R-B", "right B", "B direito"}, {"L-A", "left A", "A esquerdo"}, {"L-B", "left B", "B esquerdo"}
    };
    const auto at = static_cast<std::size_t>(slot);
    const int source = map.sources.at(at);
    const auto& label = map.profile && (source == 0 || source == 13) ? index[source == 13] :
                        map.profile && source >= 3 && source <= 6 ? index[source - 1] :
                        touch[source >= 0 && source < 13 ? static_cast<std::size_t>(source) : at];
    return compact ? label.cap : UiText(language, label.english, label.portuguese);
}

ControlArt PhysicalArt(ControlArt art, const ControlMap& map) {
    using enum ControlArt;
    static constexpr ControlArt buttons[]{Menu, LeftClick, RightClick, A, B, X, Y, LeftTrigger, RightTrigger, LeftGrip, RightGrip};
    static constexpr ControlArt index[]{LeftPad, LeftClick, RightClick, IndexRightA, IndexRightB, IndexLeftA, IndexLeftB};
    const auto mapped = [&](std::size_t key) {
        const int source = map.sources[key];
        if (map.profile && source == 13) return RightPad;
        if (map.profile && source >= 0 && source < 7) return index[source];
        return source >= 0 && source < 11 ? buttons[source] : buttons[key];
    };
    // A combined gesture icon carries the original letter. Only keep it when the letter still identifies the physical key.
    if (art == AHand && mapped(3) != A) return mapped(3);
    if ((art == BFist || art == BMagazine) && mapped(4) != B) return mapped(4);
    if (art == XHand && mapped(5) != X) return mapped(5);
    if (art == BothClicks) {
        const auto a = mapped(1), b = mapped(2);
        const auto pair = [&](ControlArt one, ControlArt two) { return (a == one && b == two) || (a == two && b == one); };
        if (pair(LeftClick, RightClick)) return BothClicks;
        if (pair(Menu, LeftClick)) return MenuLeftClick;
        if (pair(Menu, RightClick)) return MenuRightClick;
        return TwoButtons;  // the Controls tab lists the exact pair
    }
    if (map.sources[11] != 11) switch (art) {
        case LeftUp: return RightUp;
        case LeftDown: return RightDown;
        case LeftLeft: return RightLeft;
        case LeftRight: return RightRight;
        case RightDown: return LeftDown;
        default: break;
    }
    for (std::size_t i = 0; i < std::size(buttons); ++i)
        if (art == buttons[i]) return mapped(i);
    return art;
}

std::vector<std::uint8_t> DrawArt(std::string_view text, bool ringed, int size) {
    const auto shapes = ReadArt(text, ringed ? .7f : 1), ring = ReadArt(ringed ? "w ring 48 48 43 6" : "");
    Canvas canvas(size);
    canvas.Rim(ring);
    canvas.Rim(shapes);
    canvas.Draw(ring);
    canvas.Draw(shapes);
    return canvas.Bytes();
}

std::vector<std::uint8_t> DrawControl(ControlArt art, bool hold, int size) {
    const auto place = static_cast<std::size_t>(art);
    if (hold && place < std::size(kArt) && !kArt[place].held.empty()) return DrawArt(kArt[place].held, false, size);
    return DrawArt(ControlText(art), hold, size);
}

}  // namespace core
