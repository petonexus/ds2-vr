#include "decima/like_offer.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"
#include "decima/ride_offer.h"

namespace decima {
namespace {

using Address = std::uintptr_t;
constexpr unsigned kLike = 167;  // EDSFunction Common_Like
constexpr std::size_t kOperator = 0x56E0, kController = 0x5658, kPlace = 0xE8;                     // of the player
constexpr std::size_t kPluginController = 0x28, kPluginPlayer = 0x30, kPluginPad = 0x60;
constexpr std::size_t kThing = 0xC90, kLiked = 0xC94, kRefused = 0xCAE, kTicket = 0xCE4, kSince = 0xDEC;  // of the plugin
constexpr std::size_t kPrompt = 0x25140 + kLike * 0xD8;                                              // of the pad
constexpr std::size_t kAnswered = 0xA8;

// The prompt that the pad shows for a like, when it is the one that this plugin asked for.
std::optional<Address> Prompt(Address plugin) noexcept {
    Address pad = 0, controller = 0;
    unsigned function = 0, ticket = 0, shown = 0;
    std::uint8_t disabled = 0;
    if (!ReadMemory(plugin + kPluginPad, pad) || !pad || !ReadMemory(plugin + kPluginController, controller) || !controller ||
        !ReadMemory(plugin + kTicket, ticket) || ticket == UINT32_MAX || !ReadMemory(pad + kPrompt + 4, function) || function != kLike ||
        !ReadMemory(pad + kPrompt + 0x4C, shown) || shown != ticket || !ReadMemory(pad + kPrompt + 0x16, disabled) || disabled ||
        !ButtonListed(controller, kLike)) return {};
    return pad + kPrompt;
}

}  // namespace

bool LikesFor(Address plugin, Address player) noexcept {
    Address back = 0, pad = 0, controller = 0;
    return plugin && player && ReadMemory(plugin + kPluginPlayer, back) && back == player && ReadMemory(player + kOperator, pad) && pad &&
           ReadMemory(plugin + kPluginPad, back) && back == pad && ReadMemory(player + kController, controller) && controller &&
           ReadMemory(plugin + kPluginController, back) && back == controller;
}

LikeOffer ReadLikeOffer(Address plugin) noexcept {
    LikeOffer offer;
    std::uint8_t refused = 0;
    if (!ReadMemory(plugin + kThing, offer.thing) || !ReadMemory(plugin + kRefused, refused) || !offer.thing) return {};
    offer.refused = refused != 0;
    offer.open = !refused && Prompt(plugin);
    return offer;
}

LikeAnswer::LikeAnswer(Address plugin) noexcept {
    const auto prompt = plugin ? Prompt(plugin) : std::nullopt;
    if (!prompt) return;
    auto* answered = reinterpret_cast<volatile char*>(*prompt + kAnswered);
    if (!InterlockedExchange8(answered, 1)) answered_ = answered;
}

LikeAnswer::~LikeAnswer() {
    if (answered_) InterlockedExchange8(answered_, 0);
}

bool LikeGiven(Address plugin, std::uint32_t thing) noexcept {
    std::uint32_t liked = 0;
    float since = 0;
    return thing && ReadMemory(plugin + kLiked, liked) && liked == thing && ReadMemory(plugin + kSince, since) && since == 1;
}

std::optional<LikeThings> ReadLikeThings(const void* step, Address player) noexcept {
    // mov rax, [rip + list] in the step, as it begins to look.
    constexpr std::size_t kList = 0x135;
    constexpr int kMost = 65536;
    struct Thing {
        std::array<double, 3> at;
        std::uint64_t id;
    };
    const auto code = reinterpret_cast<Address>(step) + kList;
    std::array<std::uint8_t, 7> load{};
    if (!step || !ReadMemory(code, load) || load[0] != 0x48 || load[1] != 0x8B || load[2] != 0x05) return {};
    std::int32_t offset = 0;
    std::memcpy(&offset, load.data() + 3, sizeof offset);
    Address holder = 0, list = 0, things = 0;
    std::array<double, 3> own{};
    LikeThings found;
    if (!ReadMemory(code + load.size() + offset, holder) || !holder || !ReadMemory(holder, list) || !list ||
        !ReadMemory(list + 0x18, found.count) || found.count < 0 || found.count > kMost || !ReadMemory(list + 0x20, things) ||
        !ReadMemory(player + kPlace, own)) return {};
    for (int i = 0; i < found.count;) {
        std::array<Thing, 64> some;
        const int read = (std::min)(found.count - i, static_cast<int>(some.size()));
        if (!ReadMemory(things + i * sizeof(Thing), some.data(), read * sizeof(Thing))) return {};
        for (int k = 0; k < read; ++k) {
            const auto& at = some[k].at;
            const auto away = static_cast<float>(std::hypot(at[0] - own[0], at[1] - own[1], at[2] - own[2]));
            if (std::isfinite(away) && (!found.nearest || away < *found.nearest)) found.nearest = away;
        }
        i += read;
    }
    return found;
}

}  // namespace decima
