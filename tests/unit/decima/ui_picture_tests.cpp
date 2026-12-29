// The making of a UITexture from pixels, step by step as the game does it, with functions of the test in the game's place.
#include "decima/ui_picture.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ui picture: %s\n", why);
    std::exit(1);
}

std::string g_steps;
int g_card = 0;         // stands for the texture on the card
bool g_room = true;     // whether the card has any
std::uint32_t g_wide = 0;  // of the last texture
const void* g_texture = nullptr;

void* Make(void*, void** made, const std::uint32_t* size, std::uint32_t further, std::uint32_t use, std::uint32_t srgb, std::uint32_t a,
           std::uint32_t b, std::uint32_t c) {
    Check(size[0] == 4 && size[1] == 4 && size[2] == 12 && further == 0 && use == 0x89 && srgb == 1 && a == 0 && b == 0 && c == 1,
          "the card is asked as the game's own maker does");
    g_steps += "make ";
    g_wide = size[0];
    *made = g_room ? &g_card : nullptr;
    return made;
}
void Copy(void* card, void*, const void* pixels, std::uint32_t row, std::uint32_t format) {
    Check(card == &g_card && row == 16 && format == 12 && static_cast<const std::uint8_t*>(pixels)[63] == 63, "all pixels are copied, row by row");
    g_steps += "copy ";
}
void* NewTexture(void*, void* memory) {
    g_steps += "texture ";
    return memory;
}
void Fill(void* texture, void* card, const std::uint32_t* padding) {
    Check(card == &g_card && !padding[0] && !padding[1], "the texture gets what is on the card, whole");
    g_texture = texture;
    g_steps += "fill ";
}
void* NewUi(void* memory, void* texture) {
    Check(texture == g_texture, "the picture gets that texture");
    auto* bytes = static_cast<std::uint8_t*>(memory);
    std::memcpy(bytes + decima::kUiTextureWidth, &g_wide, 4);
    std::memcpy(bytes + decima::kUiTextureHeight, &g_wide, 4);
    g_steps += "picture";
    return memory;
}

void* Place(const decima::Signature& it) {
    if (it.name == decima::kMakeCardTexture.name) return reinterpret_cast<void*>(&Make);
    if (it.name == decima::kCopyToCard.name) return reinterpret_cast<void*>(&Copy);
    if (it.name == decima::kNewTexture.name) return reinterpret_cast<void*>(&NewTexture);
    if (it.name == decima::kFillTexture.name) return reinterpret_cast<void*>(&Fill);
    return it.name == decima::kNewUiTexture.name ? reinterpret_cast<void*>(&NewUi) : nullptr;
}

}  // namespace

int main() {
    std::vector<std::uint8_t> pixels(64);
    for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<std::uint8_t>(i);

    decima::UiPictures lacking;
    Check(!lacking.Make(pixels.data(), 4), "before the places are known nothing is made");
    Check(!lacking.Resolve([](const decima::Signature& it) { return it.name == decima::kFillTexture.name ? nullptr : Place(it); }) &&
              !lacking.Make(pixels.data(), 4) && g_steps.empty(),
          "with one place unknown the others are never called");

    decima::UiPictures maker;
    Check(maker.Resolve(Place) && maker.ready(), "all five are known");
    const auto* first = static_cast<const std::uint8_t*>(maker.Make(pixels.data(), 4));
    Check(first && g_steps == "make copy texture fill picture", "the steps come in the game's order");
    std::int32_t users = 0;
    std::memcpy(&users, first + decima::kUiTextureUsers, 4);
    Check(users == 1, "the mod stays a user of it for good, so the game never frees it");
    const void* first_texture = g_texture;
    const auto* second = static_cast<const std::uint8_t*>(maker.Make(pixels.data(), 4));
    Check(second != first, "another picture is another object");
    const auto named_apart = [](const void* one, const void* other) {
        const auto name = [](const void* object) { return static_cast<const std::uint8_t*>(object) + decima::kObjectName; };
        const std::uint8_t none[16]{};
        return std::memcmp(name(one), none, 16) && std::memcmp(name(other), none, 16) && std::memcmp(name(one), name(other), 16);
    };
    Check(named_apart(first, second), "each picture has a name of its own: without one the game shows the first in place of all");
    Check(named_apart(first_texture, g_texture) && named_apart(first_texture, first), "so has the texture in each");

    g_steps.clear();
    g_room = false;
    Check(!maker.Make(pixels.data(), 4) && g_steps == "make ", "a card without room gives no picture, and nothing more is done");
    Check(!maker.Make(nullptr, 4) && !maker.Make(pixels.data(), 0), "no pixels, no picture");
    return 0;
}
