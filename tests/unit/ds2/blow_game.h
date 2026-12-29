// A stand-in for the game's own row of blows: its memory as this build lays it out, and an update that does what the game's
// does with it (pseudo-code of 0x10A4390 and 0xABF8B0): it looks only in the hit part of the animation and after 50 ms, with
// a sphere of 20 cm at the joint it is told, or along the fist where the detour has it so, one hit per target and blow.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "ds2/fist_blows.h"

inline void Check(bool ok, const char* failure) {
    if (ok) return;
    std::fprintf(stderr, "fist blows: %s\n", failure);
    std::exit(1);
}

using Address = std::uintptr_t;
inline constexpr decima::MeleeTables kTables{0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666, 0x7777};
inline constexpr std::uint64_t kFoe = 0x0100000000000042, kNobody = ~0ull;

struct Block {
    explicit Block(std::size_t size) : bytes(size) {}
    std::vector<std::byte> bytes;
    Address at() const { return reinterpret_cast<Address>(bytes.data()); }
    template <class T>
    T& In(std::size_t offset) { return *reinterpret_cast<T*>(bytes.data() + offset); }
};

struct Game {
    Block state{0x200}, player{0x5800}, controller{0x7400}, plugin{0x2A00}, model{0x300}, matrices{0x30 * 60};
    bool blow = false;
    float opens = .30f, shuts = .42f;  // the hit part of its own animation
    int animated = 0x27;               // the limb of its own animation
    core::Vec3 foe{0, 1.0f, 1.25f};    // the middle of a body of 25 cm, in the model's space
    float tall = 0;                    // how far that body goes on up and down from there
    // A body of capsules, from its place on the ground. The game's query names every one that the sphere touches, in an order of
    // its own, and only the first of them counts. The detour has the one nearest to the fist, as HitNearest does.
    struct Part {
        const char* name;
        core::Vec3 a, b;
        float thick;
        float Away(core::Vec3 at) const {  // from its surface
            const auto whole = b - a;
            const float square = core::Dot(whole, whole), t = square > 0 ? std::clamp(core::Dot(at - a, whole) / square, 0.f, 1.f) : 0;
            return core::Length(at - (a + whole * t)) - thick;
        }
    };
    std::vector<Part> parts;
    struct Landed {
        const char* part;
        core::Vec3 at;  // the middle of the sphere, from his place
        float size;
    };
    std::optional<Landed> landed;      // the first hit
    std::vector<std::uint64_t> hits, began, again;  // the last: when the blow that was on began afresh
    std::vector<core::Vec3> pushes;    // the way each hit was given, in the world
    std::vector<int> limbs;            // and with which
    int updates = 0;
    decima::BodyFrame body{{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    bool along = true;                 // the detour of the sphere is there
    // Instead of that body: what the sphere of the game finds at one place in the world, and whom it hits.
    std::function<std::optional<ds2::FistTouch>(const ds2::FistBlows::Glance& glance, std::uint64_t now)> query;
    float next = 99;     // how old a blow is when its animation lets the next one follow
    bool button = false;  // B, as the game last saw it
    bool counts_after = false;  // how long it has been down is counted only after the blow has been asked and updated
    float late = 0;       // how long the animation of a blow is on before it says that the next has to wait
    bool tagged = false;  // the next blow's animation is on
    float clip = 0;            // how long the animation has been on. The age of the blow is another clock
    std::uint8_t shown = 0;    // the blow of the row that the animation says it is
    bool tags = true;          // or it says none any more, and the game takes that for the first
    float comes = 0, agreed = 0;  // how long the animation of an agreed blow takes to come on, and how long it has been
    float chosen = 0;             // the number that the animations were last chosen by
    bool jumps = true;            // they can go from the first blow of the row to its third
    int kicks = 0;                // the limb of the third blow and later ones, or 0

    Game() {
        state.In<Address>(0) = kTables.combo;
        state.In<Address>(0x98) = player.at();
        state.In<Address>(0xA0) = controller.at();
        state.In<Address>(0x190) = plugin.at();
        controller.In<Address>(0) = kTables.controller;
        player.In<Address>(0x5658) = controller.at();
        player.In<Address>(0xC8) = model.at();
        player.In<int>(0x774 + 0x27 * 4) = 20;
        player.In<int>(0x774 + 0x2B * 4) = 40;
        plugin.In<Address>(0) = kTables.plugin;
        plugin.In<Address>(0x28) = controller.at();
        model.In<Address>(0x110) = matrices.at();
        model.In<Address>(0x118) = matrices.at() + matrices.bytes.size();
        Begin();
        blow = false;
    }
    void Begin() {
        blow = true;
        plugin.In<std::uint8_t>(0x1D0) = plugin.In<std::uint8_t>(0x1D3) = 0;
        plugin.In<std::uint8_t>(0x1D2) = 4;
        player.In<float>(0x3770) = chosen = 0;
        clip = 0, shown = 0;
        Empty();
    }
    // 0x10A2DC0, as each blow begins: a new age, no attack yet, and nobody hit.
    void Empty() {
        plugin.In<float>(0x208) = 0;
        plugin.In<Address>(0x1E0) = 0;
        for (int i = 0; i < 10; ++i) plugin.In<std::uint64_t>(0x488 + 8 * i) = kNobody;
    }
    void Pose(int joint, core::Vec3 at) {
        auto* m = &matrices.In<float>(joint * 0x30);
        m[3] = at.x, m[7] = at.y, m[11] = at.z;
    }
    static constexpr float kSphere = .20f;
    const char* Touches(core::Vec3 at, float radius, bool nearest) const {
        if (!parts.empty()) {
            const Part* first = nullptr;
            for (const auto& part : parts)
                if (part.Away(at - foe) <= radius && (!first || (nearest && part.Away(at - foe) < first->Away(at - foe)))) first = &part;
            return first ? first->name : nullptr;
        }
        const auto to = foe - at;
        return core::Length({to.x, to.y, std::max(0.f, std::abs(to.z) - tall)}) <= radius + .25f ? "body" : nullptr;
    }
    void Look(core::Vec3 at, core::Vec3 way, std::uint64_t now, float size = 1, float sphere = kSphere) {
        auto* ring = &plugin.In<std::uint64_t>(0x488);
        const auto* part = Touches(at, sphere * size, core::Length(way) > 0);
        if (!part || std::find(ring, ring + 10, kFoe) != ring + 10) return;
        if (!landed) landed = {part, at - foe, sphere * size};
        *std::find(ring, ring + 10, kNobody) = kFoe;
        hits.push_back(now);
        pushes.push_back(way);
        limbs.push_back(plugin.In<int>(0x278));
    }
    void Update(ds2::FistBlows* blows, std::uint64_t now) {
        ++updates;
        Choose();
        // Until its step is the one agreed to, every update asks the animation which blow it is.
        if (auto& step = plugin.In<std::uint8_t>(0x1D3); step != plugin.In<std::uint8_t>(0x1D0)) {
            const auto agreed_to = plugin.In<std::uint8_t>(0x1D0);
            const bool on = shown != agreed_to && std::exchange(tagged, true) && agreed >= comes && (jumps || agreed_to <= shown + 1) &&
                            player.In<float>(0x3770) == static_cast<float>(agreed_to);
            if (on) shown = agreed_to, clip = 0;
            step = tags ? shown : std::uint8_t{0};
            if (step == agreed_to) Empty(), (on ? began : again).push_back(now);
        }
        if (!(plugin.In<float>(0x208) > .05f) || !(controller.In<std::uint64_t>(0x7360) >> 8 & 1)) return;
        const float sphere = state.In<Address>(0) == kTables.crate && !plugin.In<Address>(0x1E0) ? .5f : kSphere;  // a crate's first is wider
        if (!plugin.In<Address>(0x1E0)) {
            plugin.In<Address>(0x1E0) = 0x1234;
            plugin.In<int>(0x278) = kicks && plugin.In<std::uint8_t>(0x1D3) >= 2 ? kicks : animated;
        }
        const auto* m = &matrices.In<float>(player.In<int>(0x774 + plugin.In<int>(0x278) * 4) * 0x30);
        const core::Vec3 limb{m[3], m[7], m[11]};
        const auto from = body.right * limb.x + body.forward * limb.y + body.up * limb.z;
        const ds2::FistBlows::Place own{body.position[0] + from.x, body.position[1] + from.y, body.position[2] + from.z};
        if (query) {
            const auto look = [&](const ds2::FistBlows::Glance& glance) { return query(glance, now); };
            if (!(along && blows && blows->Follow(plugin.bytes.data(), own, sphere, look))) query({own}, now);
            return;
        }
        const auto look = [&](const ds2::FistBlows::Glance& glance) {
            if (glance.hits) Look(body.Point(glance.at), glance.way, now, glance.size, sphere);
            return std::optional<ds2::FistTouch>{};
        };
        if (!(along && blows && blows->Follow(plugin.bytes.data(), own, sphere, look))) Look(limb, {}, now, 1, sphere);
    }
    // One update of the player while the game is in no blow. The mod may have the update of one run for a fist, as decima::LentBlow does.
    void Lend(ds2::FistBlows& blows, std::uint64_t now) {
        if (blow || !blows.Lends(now)) return;
        plugin.In<std::uint8_t>(0x1D0) = plugin.In<std::uint8_t>(0x1D3) = shown = 0;
        controller.In<std::uint64_t>(0x7360) = 0;
        blows.Update(now, state.bytes.data(), player.at(), kTables, [&] { Update(&blows, now); }, true);
    }
    // Another blow of the row was asked for, by the button or by the mod.
    void Choose() {
        if (player.In<float>(0x3770) == chosen) return;
        chosen = player.In<float>(0x3770);
        tagged = false;
        agreed = 0;
    }
    // One frame of the player's update: the blow's age and the animation's own events, then its update of the blow.
    void Frame(ds2::FistBlows* blows, std::uint64_t now, float seconds) {
        if (!blow) return;
        plugin.In<float>(0x208) += seconds;
        clip += seconds;
        agreed += seconds;
        auto& events = controller.In<std::uint64_t>(0x7360);
        events = (events & ~(1ull << 8 | 1ull << 6)) | (clip >= opens && clip < shuts ? 1ull << 8 : 0) | (clip >= late && clip < next ? 1ull << 6 : 0);
        // 0x10A4230 and 0xFE4070: the next blow, for a B that is down and has been for less than 0.2 s.
        auto& held = plugin.In<float>(0x297C);
        const auto count = [&] { held = button ? held + seconds : 0; };
        if (!counts_after) count();
        controller.In<std::uint32_t>(0x288) = button ? 1u << 29 : 0;
        auto& wanted = plugin.In<std::uint8_t>(0x1D0);
        if (button && held < .2f && !(events >> 6 & 1) && wanted == plugin.In<std::uint8_t>(0x1D3) && wanted < plugin.In<std::uint8_t>(0x1D2)) {
            player.In<float>(0x3770) = static_cast<float>(++wanted);
        }
        Choose();
        // Slot 13 of the state: it leaves as the animation ends, but a young blow only after 5 s.
        const float whole_clip = .9f, age = plugin.In<float>(0x208);
        const bool ends = clip >= whole_clip && clip - seconds < whole_clip;
        controller.In<std::uint32_t>(0x7370) = ends ? 1u << 27 : 0;
        if (wanted == plugin.In<std::uint8_t>(0x1D3) && ((ends && age > .5f) || age > 5)) {
            blow = false;
            return;
        }
        const auto whole = std::array{events, static_cast<std::uint64_t>(plugin.In<int>(0x278))};
        const bool made = plugin.In<Address>(0x1E0) != 0;
        if (blows) blows->Update(now, state.bytes.data(), player.at(), kTables, [&] { Update(blows, now); });
        else Update(nullptr, now);
        if (counts_after) count();
        Check(events == whole[0], "after every update the animation says what it said");
        Check(!made || plugin.In<int>(0x278) == static_cast<int>(whole[1]), "and the blow has its own limb back");
    }
};
