#include "ds2/texture_room.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "core/json.h"
#include "decima/texture_store.h"
#include "ds2/card_crowd.h"
#include "ds2/eyes.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

// MB. The number `textures.cap` sets it: between what the game itself keeps one quality lower and at this one. 0, the first one, leaves it to
// the reserve, and any other is the game's, so that 6000 also turns the reserve off. In the simulator 4500 gave the card nothing back and 3500 gave
// 770 to 1000 (S063, trial 006), with no loss in still pictures.
constexpr double kByItself = 0, kHigh = 3400, kGames = 6000;

std::atomic<const live::Host*> g_host{nullptr};
std::atomic<std::uintptr_t> g_device{0};
std::atomic<const std::atomic<double>*> g_most{nullptr};
std::atomic<std::uint64_t> g_ours{0};  // the number the mod wrote last, in bytes: only the game's own numbers and this one are replaced
std::atomic<bool> g_reserve{false}, g_crowded{false};
TextureReserve g_rule;

void Hold(double most) {
    const auto device = g_device.load();
    if (!device) return;
    const bool lower = most > kHigh && most < kGames;
    const auto was = g_ours.load();
    const auto wanted = lower ? static_cast<std::uint64_t>(most) * decima::store::kMegabyte : was;
    if (lower && was && was != wanted) decima::store::Hold(device, was, false);
    g_ours = wanted;
    decima::store::Hold(device, wanted, lower);
}

void Tell(bool holds, const TextureReserve::Now& now) {
    if (g_reserve.exchange(holds) == holds) return;
    if (const auto* host = g_host.load()) {
        const auto free = std::to_string(now.free) + " MB of the card are free, " + std::to_string(now.needs) + " needed" + (now.crowded ? ", and other programs keep it busy" : "");
        host->log((holds ? "the game keeps fewer textures, the card is short of room: " + free : "the game keeps its own number of textures again: " + free).c_str());
    }
}

}  // namespace

bool TextureReserve::Holds(const Now& now, std::uint64_t ms) {
    const bool known = now.needs > 0;  // else nobody can read the card, and it stays as it was
    if (now.pair) rests_ = false;
    if (!holds_) return holds_ = known && !rests_ && (now.free < (now.pair ? now.needs : kInLoad) || (now.pair && now.crowded));
    const auto lasts = [ms](bool so, std::uint64_t& since, std::uint64_t enough) {
        if (!so) since = 0;
        else if (!since) since = ms;
        return so && ms - since >= enough;
    };
    const bool enough = lasts(now.pair && known && !now.crowded && now.free >= kEnough, enough_, kLasts), flat = lasts(!now.pair, flat_, kFlat);
    if (enough || flat) *this = {}, rests_ = flat;
    return holds_;
}

void StartTextureRoom(const live::Host& host) {
    g_host = &host;
    HearCard(&host);
    g_most = host.value("textures.cap", kByItself);
    const auto device = decima::store::DeviceOf(Find(host, decima::store::kCapsSet));
    if (!device) host.log("the caps of the textures are not found: the game keeps as many as it likes in a pair");
    g_device = device.value_or(0);
}

void HoldTextureRoom() {
    if (!g_device) return;
    const auto now = GetTickCount64();
    const bool pair = GameEyes().Showing(now) != Drawn::Flat;
    const auto* told = g_most.load();
    const double most = told ? told->load(std::memory_order_relaxed) : kGames;
    const TextureReserve::Now room{WholeEyesNeed().free, most == kByItself ? RoomToHave() : 0, pair, g_crowded};
    if (most != kByItself) g_rule = {};
    const bool holds = g_rule.Holds(room, now);
    Tell(holds, room);
    Hold(holds ? static_cast<double>(TextureReserve::kKeeps) : pair ? most : kGames);
}

void CrowdTextures(bool crowded) { g_crowded = crowded; }

void StopTextureRoom() {
    Hold(kGames);
    HearCard(nullptr);
    g_rule = {};
    g_reserve = g_crowded = false;
    g_device = 0;
    g_most = nullptr;
    g_host = nullptr;
}

std::string TextureRoomJson() {
    const auto now = decima::store::Read(g_device.load(), g_ours.load());
    core::Json json;
    if (now) json.Add("most_mb", now->most / decima::store::kMegabyte).Add("kept_mb", now->kept / decima::store::kMegabyte).Add("reserve", g_reserve.load());
    return json.Text();
}

}  // namespace ds2
