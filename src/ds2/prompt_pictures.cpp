#include "ds2/prompt_pictures.h"

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <mutex>

#include "core/json.h"
#include "decima/prompt_icon.h"
#include "decima/ui_picture.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

// An icon is 35 pixels wide in an eye and about 68 where the interface is drawn 2304 high. The game's maker gives a picture one size
// only, without smaller ones, so it must not be much larger than it is shown.
constexpr int kSize = 64;
constexpr std::size_t kArts = static_cast<std::size_t>(core::ControlArt::Count);

const live::Host* g_host = nullptr;
decima::UiPictures g_maker;
std::mutex g_lock;  // of the icons: more than one thread of the game may lay words out
// Never freed: the game may still read an icon while this version of the mod goes.
std::array<std::array<const decima::OwnIcon*, 2>, kArts> g_icons{};
std::atomic<bool> g_failed = false;
std::atomic<int> g_made = 0;
std::atomic<std::int64_t> g_slowest_us = 0;
std::atomic<std::uint64_t> g_asked[2] = {};  // a bit for each picture, tapped and held
static_assert(kArts <= 64);

}  // namespace

bool StartPromptPictures(const live::Host& host) {
    g_host = &host;
    return g_maker.Resolve([&](const decima::Signature& it) { return Find(host, it); });
}

const void* PromptPicture(core::ControlArt art, bool hold) {
    const auto place = static_cast<std::size_t>(art);
    if (!g_maker.ready() || place >= kArts) return nullptr;
    const std::lock_guard lock(g_lock);
    auto& icon = g_icons[place][hold];
    if (!icon) {
        if (g_failed) return nullptr;
        g_failed = true;  // until it is made: a fault on the way must not be met again
        const auto begin = std::chrono::steady_clock::now();
        const auto pixels = core::DrawControl(art, hold, kSize);
        const void* picture = g_maker.Make(pixels.data(), kSize);
        const auto took = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - begin).count();
        if (!picture) {
            g_host->log("prompts: the game took no picture of ours, so its own stay");
            return nullptr;
        }
        icon = new decima::OwnIcon{.tap = picture, .held = picture};
        g_failed = false;
        ++g_made;
        if (took > g_slowest_us) g_slowest_us = took;
    }
    g_asked[hold] |= 1ull << place;
    return icon;
}

std::string PromptPicturesJson() {
    const auto list = [](std::uint64_t seen) {
        std::string text = "[";
        for (; seen; seen &= seen - 1) text += (text.size() > 1 ? ", " : "") + std::to_string(std::countr_zero(seen));
        return text + "]";
    };
    return core::Json().Add("known", g_maker.ready()).Add("made", g_made.load()).Add("failed", g_failed.load()).Add("slowest_us", g_slowest_us.load())
        .Raw("tapped", list(g_asked[0])).Raw("held", list(g_asked[1])).Text();
}

}  // namespace ds2
