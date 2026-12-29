#include "decima/grenade_spawn.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "grenade launch: %s\n", why);
    std::exit(1);
}
void Put(auto& bytes, std::size_t offset, const auto& value) { std::memcpy(bytes.data() + offset, &value, sizeof value); }
std::uintptr_t At(const auto& bytes) { return reinterpret_cast<std::uintptr_t>(bytes.data()); }

// The state that throws waits for the animation's mark. A mark that is lent for one update is gone after it.
void Mark(const decima::Gun& grenade, const decima::Gun& stranger) {
    using namespace decima;
    constexpr GunTables tables{0x100, 0x200};
    constexpr std::uint64_t mark = std::uint64_t{1} << 46, others = 0xC000000001;
    alignas(16) std::array<std::byte, 0x5700> actor{};
    alignas(16) std::array<std::byte, 0x73B0> controller{}, foreign{};
    std::array<std::byte, 0x110> parent{};
    std::array<std::byte, 0x150> plugin{};
    alignas(16) std::array<std::byte, 0x1C0> state{};
    Put(actor, 0x5658, At(controller));
    Put(controller, 0, tables.controller);
    Put(controller, 0x73A0, At(parent));
    Put(controller, 0x7370, others);
    Put(parent, 0x108, At(plugin));
    Put(plugin, 0, tables.attack);
    Put(state, 0xA0, At(controller));
    Put(state, 0x190, At(plugin));
    const auto waits = [&](const Gun& gun) { return ThrowWaits(state.data(), At(actor), gun, tables); };
    const auto marks = [&] {
        std::uint64_t value = 0;
        std::memcpy(&value, controller.data() + 0x7370, sizeof value);
        return value;
    };
    Check(waits(grenade), "the local player's throw waits for its mark");
    Check(!waits(stranger) && !ThrowWaits(state.data(), At(actor) + 8, grenade, tables) && !ThrowWaits(nullptr, At(actor), grenade, tables),
          "no other weapon's, and no other player's");
    {
        const PassedMark passed(state.data());
        Check(marks() == (others | mark), "the mark is there for one update");
    }
    Check(marks() == others, "and gone after it, with the game's own as they were");
    Put(controller, 0x7370, others | mark);
    Check(!waits(grenade), "at the game's own mark nothing is left to do");
    { const PassedMark passed(state.data()); }
    Check(marks() == (others | mark), "and that one stays");
    Put(controller, 0x7370, others);
    Put(state, 0x1B4, std::uint32_t{1});
    Check(!waits(grenade), "a throw that has let go waits no more");
    Put(state, 0x1B4, std::uint32_t{0});
    Put(state, 0xA0, At(foreign));
    Check(!waits(grenade), "a state of another controller is not his");
    Check(!GrenadeMayGo(grenade) && !GrenadeMayGo(stranger), "without the game's own gate nothing leaves early");
}
}  // namespace

int main() {
    using namespace decima;
    const auto ptr = [](std::uintptr_t address) { return reinterpret_cast<void*>(address); };
    constexpr std::uintptr_t base = 0x31000000;
    const auto local = ptr(base + 0x201F50E), unrelated = ptr(base + 0x201E08D);
    Check(GrenadeCreateCaller(base, std::array{ptr(1), local}), "the grenade call can be the first game frame");
    Check(!GrenadeCreateCaller(base, std::array{unrelated, local}), "a nested rocket or other native spawn is not this throw");

    const auto refusal = ptr(base + 0xFAA256), animation = ptr(base + 0xFA74DC);
    Check(AimRefusalCaller(base, std::array{ptr(1), refusal, local}), "the check that refuses fire asks for the limits");
    Check(!AimRefusalCaller(base, std::array{animation, refusal}) && !AimRefusalCaller(base, std::array{local}) &&
          !GrenadeCreateCaller(base, std::array{refusal}), "the animation of the upper body keeps its own");

    alignas(16) std::array<std::byte, 0x2600> first{};
    std::array<std::byte, 0x2200> other{};
    std::array<std::byte, 0x640> behavior{};
    std::array<std::byte, 0x204> stored{};
    std::array<std::uintptr_t, 61> table{};
    std::array<std::byte, 0x200> params{};
    std::array<std::byte, 0x80> block{};
    constexpr std::uintptr_t player = 0x12340;
    Put(params, 0x39, std::uint8_t{2});
    Put(params, 0x3A, std::uint8_t{18});  // a hand grenade
    Put(params, 0x1D9, std::uint8_t{1});
    Put(first, 0x2180, At(params));
    Put(other, 0x2180, At(params));
    Put(block, 0x20, player);
    Put(block, 0x28, At(first));
    Put(block, 0x30, std::array{360.25, -48.5, 3.0});
    Put(block, 0x70, std::array{1.f, 3.f, .5f});
    const Gun gun{At(first), 6, 78};
    std::array<std::byte, 0x200> attack{};
    Put(attack, 0x148, At(first) + 0x20);
    Put(attack, 0x1B0, std::array{-71.f, 12.f});
    auto from_body = ReadAimFromBody(attack.data(), gun);
    Check(from_body && !from_body->refused && from_body->yaw == -71 && from_body->pitch == 12, "the aim from the body is read");
    Put(first, 0x24CB, std::uint8_t{1});
    from_body = ReadAimFromBody(attack.data(), gun);
    Check(from_body && from_body->refused, "and whether the game refused it");
    Check(!ReadAimFromBody(attack.data(), {At(other), 6, 78}), "of the grenade in the hand only");
    Put(attack, 0x1B0, std::numeric_limits<float>::quiet_NaN());
    Check(!ReadAimFromBody(attack.data(), gun), "an unreadable angle says nothing");
    Put(first, 0x24CB, std::uint8_t{0});
    std::array<std::byte, 0x28> reticle{};
    Put(reticle, 0x20, At(first) + 0x20);
    Check(GrenadeOwnsPreview(reticle.data(), gun), "the reticle points back to the equipped grenade instance");
    Put(reticle, 0x20, At(other) + 0x20);
    Check(!GrenadeOwnsPreview(reticle.data(), gun), "another copy of the same grenade cannot own the local reticle scope");
    Put(reticle, 0x20, std::uintptr_t{0});
    Check(!GrenadeOwnsPreview(reticle.data(), gun), "a native reticle with no selected weapon keeps its own behavior");
    const Gun launcher{At(first), 4, 61};
    Put(params, 0x3A, std::uint8_t{13});  // a grenade launcher
    Put(reticle, 0x20, At(first) + 0x20);
    Check(OwnsPreview(reticle.data(), launcher) && !GrenadeOwnsPreview(reticle.data(), launcher), "a launcher's preview is no hand grenade's");
    Check(!OwnsPreview(reticle.data(), {At(other), 4, 61}) && !OwnsPreview(nullptr, launcher), "nor that of another launcher");
    std::array<std::byte, 0x20> plugin{};
    Put(reticle, 0x10, At(plugin));
    for (const std::int32_t state : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}) {
        Put(plugin, 0x14, state);
        Check(PreviewDraws(reticle.data()) == (state >= 4 && state <= 6), "the arc is drawn from the aim to the throw");
    }
    Put(params, 0x3A, std::uint8_t{18});
    Put(reticle, 0x10, std::uintptr_t{0});
    Check(!PreviewDraws(reticle.data()) && !PreviewDraws(nullptr), "and never for a reticle without its plugin");
    table[46] = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x201F260;
    Put(first, 0x21C0, At(behavior));
    Put(behavior, 0, At(table));
    Put(behavior, 0x50, At(first));
    Check(ReadGrenadeThrowRequest(behavior.data(), gun) == std::uint32_t{0}, "the slot can be entered with no pending request");
    Mark(gun, {At(other), 6, 78});
    Put(behavior, 0x5BC, std::uint32_t{1});
    Check(ReadGrenadeThrowRequest(behavior.data(), gun) == std::uint32_t{1} &&
          !ReadGrenadeThrowRequest(other.data(), gun), "only the verified linked behaviour supplies the pending count");
    const auto get = [&]<typename T>(std::size_t offset) {
        T value{};
        std::memcpy(&value, first.data() + offset, sizeof value);
        return value;
    };
    constexpr auto before = std::array{1.f, 3.f, .5f, 0.f};
    Put(first, 0x2500, 1L);
    Put(first, 0x25F0, before);
    Check(!TakeGrenadeVelocity(other.data(), gun, {4, 5, 6}) &&
          !TakeGrenadeVelocity(behavior.data(), gun, {NAN, 0, 0}) &&
          get.operator()<long>(0x2500) == 1 && get.operator()<std::array<float, 4>>(0x25F0) == before,
          "a foreign behaviour or invalid motion cannot alter the game velocity");
    const auto velocity = TakeGrenadeVelocity(behavior.data(), gun, {4, 5, 6});
    Check(velocity && get.operator()<std::array<float, 4>>(0x25F0) == std::array{4.f, 5.f, 6.f, 0.f} &&
          get.operator()<long>(0x2500) == (1L | 128), "the local throw finds its motion and preserves the native target flag");
    Put(first, 0x2500, 1L | 128 | 32);  // the original call may change another flag
    GiveBackGrenadeVelocity(*velocity);
    Check(get.operator()<std::array<float, 4>>(0x25F0) == before && get.operator()<long>(0x2500) == (1L | 32),
          "restoring the scope leaves the game's other flags intact");
    // The place: a WorldTransform, three doubles and then the turn, which stays that of the grenade in the hand.
    struct Place {
        std::array<double, 3> at;
        std::array<float, 10> turn;
        bool operator==(const Place&) const = default;
    };
    static_assert(sizeof(Place) == 0x40);
    const Place in_hand{{100, 200, 30}, {0, 1, 0, -1, 0, 0, 0, 0, 1, 0}}, games{{1, 2, 3}, {1, 0, 0, 0, 1, 0, 0, 0, 1, 0}};
    Put(first, 0x2500 + 0xB0, games);
    Check(TakeGrenadeVelocity(behavior.data(), gun, {4, 5, 6}, std::array{7., 8., 9.}) && get.operator()<Place>(0x25B0) == games &&
          !(get.operator()<long>(0x2500) & 64), "a grenade without a readable place of its own leaves the start to the game");
    Put(first, 0x2500, 1L);
    Put(first, 0x25F0, before);
    Put(first, 0xE8, in_hand);
    Check(!TakeGrenadeVelocity(behavior.data(), gun, {4, 5, 6}, std::array{7., std::numeric_limits<double>::quiet_NaN(), 9.})->place,
          "nor does a place that is no number count");
    Put(first, 0x2500, 1L);
    Put(first, 0x25F0, before);
    const auto both = TakeGrenadeVelocity(behavior.data(), gun, {4, 5, 6}, std::array{7., 8., 9.});
    Check(both && both->place && get.operator()<Place>(0x25B0) == Place{{7, 8, 9}, in_hand.turn} && get.operator()<long>(0x2500) == (1L | 64 | 128),
          "the grenade starts at the hand, turned as it is there");
    GiveBackGrenadeVelocity(*both);
    Check(get.operator()<Place>(0x25B0) == games && get.operator()<long>(0x2500) == 1L && get.operator()<std::array<float, 4>>(0x25F0) == before,
          "and the game gets all of it back");
    Put(behavior, 0x624, GrenadeStock{3, 2});
    Check(ReadGrenadeStock(gun) == GrenadeStock{3, 2}, "read loaded and reserve from the verified weapon behaviour");
    Put(behavior, 0x2F0, std::int32_t{2});
    Put(behavior, 0x6A + 2 * 0x28, std::uint8_t{19});
    Put(behavior, 0x2F8, std::uint32_t{7});
    Put(behavior, 0x300, At(stored));
    Put(stored, 0x200, std::int32_t{2});
    Put(stored, 0, std::uint8_t{20});
    Put(stored, 4, std::uint32_t{100});
    Put(stored, 8, std::uint8_t{19});
    Put(stored, 12, std::uint32_t{2});
    Check(ReadStoredGrenadeStock(gun) == GrenadeStock{7, 2} && ReadGrenadeStock(gun) == GrenadeStock{3, 2},
          "stored loaded and tagged reserve are independent of the active fields");
    const auto gone = [&](GrenadeStock used, GrenadeStock kept) {
        Put(behavior, 0x624, used);
        Put(behavior, 0x2F8, kept.loaded);
        Put(stored, 12, kept.reserve);
        return GrenadesGone(gun);
    };
    Check(!gone({0, 0}, {1, 3}) && !gone({0, 0}, {0, 1}), "a grenade at the body has none in use and is not gone");  // simulator run S018
    Check(!gone({1, 0}, {0, 0}) && !gone({0, 2}, {0, 0}), "nor is one in the hand whose count was not kept yet");
    Check(gone({0, 0}, {0, 0}), "with none in either count it is");
    Put(stored, 0, std::uint8_t{19});
    Check(!GrenadesGone(gun), "a count that cannot be read is no empty hand");
    gone({3, 2}, {7, 2});
    Check(!ReadStoredGrenadeStock(gun), "two reserve rows for the same tag are ambiguous");
    Put(stored, 0, std::uint8_t{20});
    Put(behavior, 0x2F0, std::int32_t{-1});
    Check(!ReadStoredGrenadeStock(gun), "an unreadable or unknown mode cannot establish zero stock");
    Put(behavior, 0x50, At(other));
    Check(!ReadGrenadeStock(gun) && !ReadGrenadeThrowRequest(behavior.data(), gun),
          "a different behavior owner cannot supply either stock or the throw request");
    Put(behavior, 0x50, At(first));
    table[46] = 0;
    Check(!ReadGrenadeStock(gun), "a non-grenade behavior cannot interpret these fields as grenade stock");
    const auto launch = ReadGrenadeLaunch(block.data(), player, gun);
    Check(launch && launch->model == 78 && launch->start[0] == 360.25 && launch->velocity[1] == 3,
          "the native spawn block has the actual position and velocity");
    Check(!ReadGrenadeLaunch(block.data(), player + 1, gun) &&
          !ReadGrenadeLaunch(block.data(), player, {At(other), 6, 78}),
          "another actor or another instance of the same model cannot count");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Put(block, 0x74, nan);
    Check(!ReadGrenadeLaunch(block.data(), player, gun), "corrupt velocity is unavailable");
    Put(block, 0x74, 3.f);
    Put(params, 0x1D9, std::uint8_t{0});
    Check(!ReadGrenadeLaunch(block.data(), player, gun), "a throwing-category tool is not a hand grenade");
}
