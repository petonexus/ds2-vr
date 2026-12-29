// The arm run against the game's rate easing, and the breath request against the game's shared movement limits.
#include "decima/run_rate.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "run rate: %s\n", why);
    std::exit(1);
}

struct Player {
    std::vector<std::byte> entity = std::vector<std::byte>(0x5800), parameters = std::vector<std::byte>(0x1300);
    template <class T> void Put(std::vector<std::byte>& object, std::size_t at, T value) { std::memcpy(object.data() + at, &value, sizeof value); }
    float Get(std::size_t at) const {
        float value;
        std::memcpy(&value, parameters.data() + at, sizeof value);
        return value;
    }
    Player() {
        Put(entity, 0x56C8, parameters.data());
        Pace(3);
        for (const auto at : {0x560, 0x564, 0x56C}) Put(parameters, at, 1.f);
    }
    void Pace(int pace) { Put(parameters, 0x34C, pace); }
    // As 0xE04BD0 makes metres a second of the pace: a floor, and of what is above it the part of the stick, or less with the breath held.
    float Speed() const { return Get(0x578) + (std::max(6 * Get(0x56C), Get(0x574)) - Get(0x578)) * std::min(Get(0x38C), Get(0x470)); }
    // As 0xE46980: each rate goes a part of the way to what the ground and the load allow now.
    void Update(float allowed, float part = .1f) {
        for (const auto at : {0x560, 0x564, 0x56C}) Put(parameters, at, Get(at) + (allowed - Get(at)) * part);
    }
};

}  // namespace

int main() {
    Player player, plain;
    decima::RunRate rate;
    for (int i = 0; i < 600; ++i) {
        const float allowed = i < 300 ? 1.f : .7f;  // level ground, then a hill
        rate.Restore(player.parameters.data());
        player.Update(allowed);
        plain.Update(allowed);
        Check(rate.Raise(player.parameters.data(), player.entity.data(), 1.1f), "a run is raised");
        Check(std::abs(player.Get(0x564) - 1.1f * plain.Get(0x564)) < 1e-4f && std::abs(player.Get(0x56C) - 1.1f * plain.Get(0x56C)) < 1e-4f,
              "by exactly the factor, however long it lasts, and the hill and the load still count");
        Check(player.Get(0x560) == plain.Get(0x560), "the walk stays as it was");
    }
    rate.Restore(player.parameters.data());
    Check(player.Get(0x564) == plain.Get(0x564) && player.Get(0x56C) == plain.Get(0x56C), "the game gets its own rates back");
    rate.Restore(player.parameters.data());
    Check(player.Get(0x564) == plain.Get(0x564), "once");

    for (const int pace : {0, 1, 2, 4}) {
        player.Pace(pace);
        Check(!rate.Raise(player.parameters.data(), player.entity.data(), 1.1f) && player.Get(0x564) == plain.Get(0x564), "only a run");
    }
    player.Pace(3);
    Player other;
    Check(!rate.Raise(player.parameters.data(), other.entity.data(), 1.1f) && !rate.Raise(player.parameters.data(), nullptr, 1.1f),
          "only this player");
    for (const float factor : {1.f, .5f, 1.7f, std::nanf("")})
        Check(!rate.Raise(player.parameters.data(), player.entity.data(), factor), "only a little faster");
    Check(rate.Raise(player.parameters.data(), player.entity.data(), 1.6f) && std::abs(player.Get(0x56C) - 1.6f * plain.Get(0x56C)) < 1e-4f, "up to the most that the menu has");
    rate.Restore(player.parameters.data());
    for (const float odd : {0.f, 40.f, std::nanf("")}) {
        player.Put(player.parameters, 0x56C, odd);
        Check(!rate.Raise(player.parameters.data(), player.entity.data(), 1.1f) && player.Get(0x564) == plain.Get(0x564),
              "a number that is no rate changes nothing");
    }
    player.Put(player.parameters, 0x56C, 1.f);
    Check(rate.Raise(player.parameters.data(), player.entity.data(), 1.1f), "again a run");
    player.Put(player.parameters, 0x564, .4f);  // the game writes its own meanwhile
    rate.Restore(player.parameters.data());
    Check(player.Get(0x564) == .4f && player.Get(0x56C) == 1.f, "what the game wrote since stays");

    Player low;
    const auto module = reinterpret_cast<std::uintptr_t>(&low);
    const auto breath = reinterpret_cast<void*>(module + 0x10DEFA6);
    const auto unrelated = reinterpret_cast<void*>(module + 0xE430EA);
    std::array<void*, 2> own_call{reinterpret_cast<void*>(module + 0x4000000), breath}, other_call{unrelated, breath};
    const auto limit = [&](int slot, float part, const auto& stack) {
        return decima::BreathLimit(low.parameters.data(), low.entity.data(), slot, part, module, stack);
    };
    Check(limit(6, .1f, own_call) == 1.f, "the breath's own request leaves the whole range of movement available");
    Check(limit(4, .1f, own_call) == .1f && limit(6, .2f, own_call) == .2f && limit(6, .1f, other_call) == .1f,
          "other slots, values and immediate game callers keep the limit they requested");
    Check(decima::BreathLimit(low.parameters.data(), other.entity.data(), 6, .1f, module, own_call) == .1f,
          "a request on behalf of another player keeps its limit");

    // The engine combines slots by taking their minimum. Neutralizing slot 6 retains the independent state limit and the stick.
    low.Pace(1);
    low.Put(low.parameters, 0x38C, .9f);
    low.Put(low.parameters, 0x574, .1f);
    low.Put(low.parameters, 0x578, .1f);
    low.Put(low.parameters, 0x57C, .3f);
    for (const float ground_rate : {.57f, .44f, .2f}) {
        low.Put(low.parameters, 0x56C, ground_rate);
        for (const float state : {0.f, .35f, .65f, 1.f}) {
            low.Put(low.parameters, 0x470, state);
            const float ordinary = low.Speed();
            low.Put(low.parameters, 0x470, std::min(limit(6, .1f, own_call), state));
            Check(low.Speed() == ordinary, "the breath keeps the speed of this ground and every other limit, including a complete stop");
            const auto speed = decima::RunRate::Read(low.parameters.data(), low.entity.data());
            Check(speed.made == ordinary && speed.moved == .3f, "the status sees the same speed and the mover's previous speed");
        }
    }
    std::vector<std::byte> request(0x250), life(0x1A0);
    low.Put(request, 0x38, low.parameters.data());
    low.Put(request, 0x40, life.data());
    low.Put(low.parameters, 0x37C, 1);
    low.Put(life, 0x198, 4);
    const decima::StickWish stick{-.3f, .4f, 0, 7};
    low.Put(low.parameters, 0x12B0, stick);
    const decima::StickWish limited{-.12f, .16f, 0, 0};
    auto wish = limited;
    Check(decima::CrouchedWish(request.data(), low.entity.data(), wish) && wish[0] == -.3f && wish[1] == .4f && wish[3] == 0,
          "restore only the stick in the same direction, leaving the fourth word");
    for (const auto& refuse : {decima::StickWish{}, decima::StickWish{.2f, 0, 0}, decima::StickWish{-.06f, .08f, 0}}) {
        wish = refuse;
        Check(!decima::CrouchedWish(request.data(), low.entity.data(), wish) && wish == refuse, "respect stops, steering and other limits");
    }
    wish = limited;
    Check(!decima::CrouchedWish(request.data(), other.entity.data(), wish), "other player");
    for (auto blocked : {0, 16, 20}) {
        low.Put(life, 0x198, blocked);
        Check(!decima::CrouchedWish(request.data(), low.entity.data(), wish), "not held or out of breath");
    }
    low.Put(life, 0x198, 4);
    low.Put(low.parameters, 0x37C, 0);
    Check(!decima::CrouchedWish(request.data(), low.entity.data(), wish), "standing");
    low.Put(low.parameters, 0x37C, 1);
    for (float amplitude : {0.f, .1f, .2f, 2.f, std::nanf("")}) {
        low.Put(low.parameters, 0x12B0, decima::StickWish{amplitude, 0, 0});
        wish = {.2f, 0, 0, 0};
        Check(!decima::CrouchedWish(request.data(), low.entity.data(), wish), "neutral, slow or invalid stick");
    }
    Check(decima::RunRate::Read(low.parameters.data(), other.entity.data()).moved == 0, "of this player alone");
}
