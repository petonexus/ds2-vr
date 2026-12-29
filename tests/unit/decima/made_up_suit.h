// A player in the game's memory, made up for the tests: his model, his parts, and the assets of a suit.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "decima/player_meshes.h"

namespace made_up {

constexpr decima::PlayerMeshTables kTables{0xA010, 0xB020, 0xC030, 0xD040, 0xD050, 0xD060, 0xD070, 0xD080, 0xD090, 0xD0A0, 0xD0B0, 0xD0C0, 0xD0D0};

inline void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "player meshes: %s\n", why);
    std::exit(1);
}

void Put(auto& block, std::size_t at, const auto& value) {
    std::memcpy(block.data() + at, &value, sizeof value);
}

struct Fixture {
    std::array<std::byte, 0x5800> player{};
    std::array<std::byte, 0x2EB0> model{};
    std::array<std::byte, 0xC0> glove{};
    std::array<std::byte, 0x80> render{}, resource{};
    std::array<std::byte, 0xA0> asset{};
    std::array<std::byte, 0x30 * 5> parts{};
    std::array<std::byte, 0x18 * 2> variants{};
    std::array<std::uint32_t, 2> gloves{502, 503}, other_gloves{601, 602};
    std::array<std::uint32_t, 5> names{501, 502, 503, 504, 505};
    std::array<void*, 1> components{glove.data()};

    Fixture() {
        Put(player, 0x5720, model.data());
        Put(player, 0xA8, components.data());
        Put(player, 0xB0, 1u);
        Put(player, 0xD8, render.data());
        Put(model, 0, kTables.model);
        Put(model, 0x48, player.data());
        Put(glove, 0, kTables.glove);
        Put(glove, 0x48, player.data());
        Put(glove, 0x30, resource.data());
        Put(glove, 0x50, std::uint8_t{2});
        Put(glove, 0x80, std::uint8_t{2});
        Put(glove, 0xB0, std::uint8_t{1});
        Put(resource, 0, kTables.glove_resource);
        Put(resource, 0x20, 2u);
        Put(resource, 0x28, variants.data());
        Put(variants, 0, std::uint8_t{1});
        Put(variants, 8, 2u);
        Put(variants, 0x10, other_gloves.data());
        Put(variants, 0x18, std::uint8_t{2});
        Put(variants, 0x20, 2u);
        Put(variants, 0x28, gloves.data());
        Put(render, 0x30, asset.data());
        Put(render, 0x50, 5u);
        Put(render, 0x58, parts.data());
        Put(asset, 0x88, 5u);
        Put(asset, 0x90, names.data());
        for (std::size_t i = 0; i < names.size(); ++i) {
            Put(parts, i * 0x30 + 8, player.data());
            Put(parts, i * 0x30 + 0x28, static_cast<std::int32_t>(i));
        }
        Put(parts, 4 * 0x30 + 8, asset.data());
    }

    auto Read(decima::GloveReport* report = nullptr) const {
        return decima::FindGloveMeshes(model.data(), player.data(), kTables, report);
    }
};

// Joints of the player's skeleton: 0 root, 1 chest, then for the left and the right arm: upper arm, elbow, wrist and 15 of fingers.
constexpr std::uint16_t kChest = 1, kArm = 2, kPerArm = 18;
constexpr std::uint16_t Elbow(int side) { return static_cast<std::uint16_t>(kArm + side * kPerArm + 1); }
constexpr std::uint16_t Wrist(int side) { return static_cast<std::uint16_t>(kArm + side * kPerArm + 2); }

struct Skeleton {
    static constexpr std::size_t kCount = kArm + 2 * kPerArm;
    std::vector<std::string> names{"JNT_CB_000_root", "JNT_CB_005_spine"};
    std::vector<std::int16_t> parents{-1, 0};
    std::array<std::byte, 0x20 * kCount> joints{};
    std::array<std::byte, 0x88> header{};

    Skeleton() {
        for (const std::string side : {"L", "R"}) {
            const auto first = static_cast<std::int16_t>(names.size());
            for (const auto* name : {"001_arm", "002_arm", "003_hand"}) names.push_back("JNT_" + side + "B_" + name);
            parents.insert(parents.end(), {1, first, static_cast<std::int16_t>(first + 1)});
            const char* fingers[]{"thumb", "index", "middle", "ring", "pinky"};
            for (int finger = 0; finger < 5; ++finger) for (int joint = 0; joint < 3; ++joint) {
                parents.push_back(static_cast<std::int16_t>(joint ? names.size() - 1 : first + 2));
                names.push_back("JNT_" + side + "H_0" + std::to_string(5 - finger) + std::to_string(joint) + "_" + fingers[finger]);
            }
        }
        Check(names.size() == kCount, "the fixture names every joint");
        for (std::size_t i = 0; i < kCount; ++i) {
            Put(joints, i * 0x20 + 0x10, names[i].c_str());
            Put(joints, i * 0x20 + 0x1C, parents[i]);
        }
        Put(header, 0, kTables.skeleton);
        Put(header, 0x30, static_cast<std::int32_t>(kCount));
        Put(header, 0x34, static_cast<std::int32_t>(kCount));
        Put(header, 0x38, joints.data());
    }
};

// One art part: its resource, its skinned mesh and the joints that move it.
struct Asset {
    std::array<std::byte, 0xE0> part{};
    std::array<std::byte, 0x80> mesh{}, wrapper{};
    std::array<std::byte, 0x30> list{};
    std::array<std::byte, 0x20> chain{};
    std::vector<std::uint16_t> joints;
};

void PutList(auto& block, std::size_t at, std::size_t count, const void* data) {
    Put(block, at, static_cast<std::uint32_t>(count));
    Put(block, at + 4, static_cast<std::uint32_t>(count));
    Put(block, at + 8, data);
}

// The same player with the assets of a suit: a jacket, a hand for each side, trousers and something that hangs from him.
struct Suit : Fixture {
    Skeleton skeleton;
    std::array<std::byte, 0xA0> body{};
    std::array<Asset, 5> assets;
    std::array<void*, 5> resources{};

    static std::vector<std::uint16_t> Hand(int side) {
        std::vector<std::uint16_t> joints{Elbow(side), Wrist(side)};
        for (std::uint16_t i = 1; i <= 15; ++i) joints.push_back(static_cast<std::uint16_t>(Wrist(side) + i));
        return joints;
    }

    void Move(std::size_t part, std::vector<std::uint16_t> joints) {
        auto& a = assets[part];
        a.joints = std::move(joints);
        PutList(a.list, 0x20, a.joints.size(), a.joints.data());
    }

    // A mesh behind a chain of details or a group of meshes.
    void Wrap(std::size_t part, bool chain) {
        auto& a = assets[part];
        Put(a.wrapper, 0, chain ? kTables.lod : kTables.multi);
        Put(a.chain, 0, chain ? static_cast<const void*>(nullptr) : a.mesh.data());
        if (chain) {
            Put(a.chain, 0, 12.5f);  // metres
            Put(a.chain, 8, a.mesh.data());
        }
        PutList(a.wrapper, chain ? 0x68 : 0x60, 1, a.chain.data());
        Put(a.part, 0x20, a.wrapper.data());
    }

    explicit Suit(std::uint32_t first_name) {
        Put(asset, 0, kTables.art_parts);
        Put(asset, 0x20, body.data());
        Put(body, 0, kTables.art_model);
        PutList(body, 0x20, resources.size(), resources.data());
        for (std::size_t i = 0; i < assets.size(); ++i) {
            names[i] = first_name + static_cast<std::uint32_t>(i);  // a suit of its own, so no other test's reading applies
            auto& a = assets[i];
            resources[i] = a.part.data();
            Put(a.part, 0, kTables.part);
            Put(a.part, 0x20, a.mesh.data());
            Put(a.part, 0xD0, names[i]);
            Put(a.mesh, 0, kTables.skinned);
            Put(a.mesh, 0x60, skeleton.header.data());
            Put(a.mesh, 0x78, a.list.data());
            Put(a.list, 0, kTables.joint_list);
            Put(parts, i * 0x30, a.part.data());
            Put(parts, i * 0x30 + 0x2D, std::uint8_t{1});
        }
        Move(0, {kChest, kArm, Elbow(0), Wrist(0), kArm + kPerArm, Elbow(1), Wrist(1)});
        Move(1, Hand(0));
        Move(2, Hand(1));
        Move(3, {0});
        Move(4, Hand(1));
        Put(player, 0xB0, 0u);  // no glove item, as with the clothes he wore
    }
};

}  // namespace made_up
