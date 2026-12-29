#include "core/art_shapes.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <optional>
#include <span>

namespace core {
namespace {

using Kind = ArtShape::Kind;
using Ink = ArtShape::Ink;

struct Text {
    std::string_view name, art;
};

constexpr Text kParts[] = {
    {"button", "w disc 48 48 43"},
    {"cap", "w disc 38 38 34"},
    {"palm", "y box 30 46 76 92 15; y line 12 36:52 31:18; y line 12 48:48 47:9; y line 12 60:48 63:12; y line 12 71:54 79:27; y line 13 38:78 13:54"},
    {"fist", "y box 14 34 80 88 16; y line 16 23:40 23:26; y line 16 39:36 39:20; y line 16 55:36 55:20; y line 16 71:40 71:26; "
             "d line 7 31:30 31:54; d line 7 47:28 47:54; d line 7 63:30 63:54; d line 8 24:64 58:64 64:72"},
    {"point", "y line 15 34:50 34:14; y box 22 42 80 88 14; y line 14 50:48 50:42; y line 14 64:50 64:44; d line 6 42:42 42:58; d line 6 57:44 57:60; "
              "y line 13 24:66 14:54"},
    {"thumb", "w box 6 54 22 88 4; y poly 9 36:60 48:34 46:18 54:16 60:30 58:44 58:60; y box 26 46 84 88 13; d line 5 58:58 80:58; "
              "d line 5 58:68 82:68; d line 5 58:78 80:78"},
    {"magazine", "y poly 6 26:14 62:14 72:86 36:86; d line 7 34:34 64:34; d line 7 37:52 67:52"},
    {"handle", "w disc 54 34 27; w poly 8 48:44 72:44 74:82 54:82"},
    {"trigger", "use handle 1 0 0; y poly 4 27:20 27:50 15:62 9:58 10:30"},
    {"grip", "use handle 1 0 0; y poly 4 40:60 41:80 27:80 24:60"},
    {"two", "w disc 37 48 32"},
    {"click", "w disc 48 55 27; w box 24 84 72 92 4; y line 9 48:6 48:16; y poly 2.5 33:14 63:14 48:29"},
    {"bust", "w disc 40 36 22; w poly 7 12:89 20:76 32:70 48:70 60:76 67:89"},
    {"ear", "use bust 1 0 0; y disc 71 37 10; y line 10 73:45 82:88"},
    {"way", "d disc 68 69 28"},
    {"arm", "w line 22 6:76 62:76; w disc 74 76 12; d box 20 60 48 92 6; w box 25 65 43 87 3"},
    // For the gestures: the player from the front, the side and behind, and the things he has to do with.
    {"ahead", "y line 9 14:48 58:48; y poly 2 54:30 54:66 80:48"},
    {"up", "y line 9 48:82 48:38; y poly 2 30:42 66:42 48:16"},
    {"down", "y line 9 48:14 48:58; y poly 2 30:54 66:54 48:80"},
    {"front", "w disc 48 19 13; w poly 6 34:42 62:42 58:78 38:78; d box 36 14 60 24 4"},
    {"side", "w disc 40 19 13; w poly 6 34:42 48:42 48:80 34:80; d box 43 13 59 24 4; w box 46 15 57 22 2"},
    {"behind", "w disc 48 17 12; w poly 6 30:38 66:38 61:86 35:86"},
    {"crate", "w box 16 24 80 74 6; d line 5 16:42 80:42; d box 40 36 56 50 3"},
    {"sheet", "w poly 4 10:26 34:16 62:26 86:16 86:72 62:82 34:72 10:82; d line 4 34:16 34:72; d line 4 62:26 62:82"},
    {"gun", "w poly 3 6:34 70:34 70:46 44:46 40:52 34:52 34:46 6:46; w line 7 70:39 92:39; w poly 3 12:46 24:46 18:70 6:70"},
    {"gem", "w poly 2 48:20 66:44 48:78 30:44; d line 4 34:44 62:44"},
    {"steps", "w line 7 30:4 30:92; w line 7 66:4 66:92; w line 6 30:22 66:22; w line 6 30:46 66:46; w line 6 30:70 66:70"},
};

constexpr Text kLetters[] = {
    {"A", "line 32:68 48:28 64:68; line 38:55 58:55"},
    {"B", "line 37:28 37:68; line 37:28 50:28; line 37:47 52:47; line 37:68 52:68; arc 50 37.5 9.5 -90 90; arc 52 57.5 10.5 -90 90"},
    {"L", "line 38:28 38:68 61:68"},
    {"R", "line 37:68 37:28 51:28; arc 51 38 10 -90 90; line 51:48 37:48; line 50:48 62:68"},
    {"X", "line 34:28 62:68; line 62:28 34:68"},
    {"Y", "line 33:28 48:49 63:28; line 48:49 48:68"},
};

constexpr Text kKinds[] = {{"disc", ""}, {"ring", ""}, {"arc", ""}, {"line", ""}, {"poly", ""}, {"box", ""}};  // in the order of Kind
constexpr float kMiddle = kArtUnits / 2, kGap = 5;
constexpr int kDeep = 4;  // how many texts one in the other: a text that uses itself ends there

std::string_view Next(std::string_view& text, char end) {
    const auto at = std::min(text.find(end), text.size());
    auto part = text.substr(0, at);
    text.remove_prefix(std::min(at + 1, text.size()));
    return part;
}
std::string_view Word(std::string_view& text) {
    while (text.starts_with(' ')) text.remove_prefix(1);
    return Next(text, ' ');
}
std::vector<float> Numbers(std::string_view text) {
    std::vector<float> numbers;
    for (auto word = Word(text); !word.empty(); word = Word(text)) {
        while (!word.empty()) {
            const auto number = Next(word, ':');
            std::from_chars(number.data(), number.data() + number.size(), numbers.emplace_back());
        }
    }
    return numbers;
}

std::optional<std::size_t> Find(std::span<const Text> texts, std::string_view name) {
    const auto at = std::ranges::find(texts, name, &Text::name);
    return at == texts.end() ? std::nullopt : std::optional(static_cast<std::size_t>(at - texts.begin()));
}

// From the units of a text to those of the picture.
struct Place {
    float scale = 1, x = 0, y = 0;
    bool flip = false;
    Place Of(float k, float dx, float dy, bool mirrored) const {
        return {scale * k, x + scale * (flip ? -dx : dx), y + scale * dy, flip != mirrored};
    }
    ArtPoint To(float px, float py) const {
        return {kMiddle + x + scale * (flip ? kMiddle - px : px - kMiddle), kMiddle + y + scale * (py - kMiddle)};
    }
};

class Reader {
public:
    std::vector<ArtShape> shapes;

    void Read(std::string_view art, const Place& place, int depth = 0) {
        while (!art.empty()) {
            auto part = Next(art, ';');
            const auto first = Word(part), name = Word(part);
            const auto n = Numbers(part);
            if (first == "use" || first == "flip" || first == "over") {
                const auto inner = Find(kParts, name);
                if (!inner || n.size() < 3 || depth >= kDeep) continue;
                const auto where = place.Of(n[0], n[1], n[2], first == "flip");
                if (first == "over") Gap(kParts[*inner].art, where, depth + 1);
                Read(kParts[*inner].art, where, depth + 1);
            } else if (first == "say") {
                if (n.size() >= 4) Letter(name, n, place);
            } else if (first == "w" || first == "d" || first == "y") {
                Add(name, n, place, first == "w" ? Ink::White : first == "y" ? Ink::Amber : Ink::Dark);
            }
        }
    }

private:
    // What is not dark itself, once more in dark and wider.
    void Gap(std::string_view art, const Place& place, int depth) {
        Reader inner;
        inner.Read(art, place, depth);
        for (auto& shape : inner.shapes) {
            if (shape.ink == Ink::Dark) continue;
            shape.ink = Ink::Dark;
            shape.wider = kGap;
            shapes.push_back(std::move(shape));
        }
    }

    // A letter is never mirrored, and its thickness is given beside its size.
    void Letter(std::string_view name, const std::vector<float>& n, const Place& place) {
        const auto letter = Find(kLetters, name);
        if (!letter) return;
        auto at = place.Of(n[0], n[1] - kMiddle, n[2] - kMiddle, false);
        at.flip = false;
        for (auto lines = kLetters[*letter].art; !lines.empty();) {
            auto part = Next(lines, ';');
            const auto shape = Word(part);
            auto stroke = Numbers(part);
            stroke.insert(stroke.begin() + (shape == "arc" ? std::min<std::ptrdiff_t>(3, std::ssize(stroke)) : 0), n[3]);
            Add(shape, stroke, at, Ink::Dark);
        }
    }

    void Add(std::string_view name, const std::vector<float>& n, const Place& place, Ink ink) {
        const auto known = Find(kKinds, name);
        if (!known) return;
        ArtShape shape{.kind = static_cast<Kind>(*known), .ink = ink};
        const auto points = [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i + 1 < last; i += 2) shape.at.push_back(place.To(n[i], n[i + 1]));
        };
        switch (shape.kind) {
        case Kind::Disc:
        case Kind::Ring:
        case Kind::Arc:
            if (n.size() < (shape.kind == Kind::Disc ? 3u : shape.kind == Kind::Ring ? 4u : 6u)) return;
            points(0, 2);
            shape.size = n[2] * place.scale;
            if (shape.kind != Kind::Disc) shape.thick = n[3] * place.scale;
            if (shape.kind == Kind::Arc) shape.from = place.flip ? 180 - n[5] : n[4], shape.to = place.flip ? 180 - n[4] : n[5];
            break;
        case Kind::Line:
            if (n.size() < 5) return;
            points(1, n.size());
            shape.thick = n[0] * place.scale;
            break;
        case Kind::Poly:
            if (n.size() < 7) return;
            points(1, n.size());
            shape.size = n[0] * place.scale;
            break;
        case Kind::Box:
            if (n.size() < 5) return;
            points(0, 4);
            if (shape.at[0].x > shape.at[1].x) std::swap(shape.at[0].x, shape.at[1].x);
            shape.size = n[4] * place.scale;
            break;
        }
        shapes.push_back(std::move(shape));
    }
};

}  // namespace

std::vector<ArtShape> ReadArt(std::string_view text, float scale) {
    Reader reader;
    reader.Read(text, {.scale = scale});
    return std::move(reader.shapes);
}

}  // namespace core
