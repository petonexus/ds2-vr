// The player's own body while a scene plays, in memory made up for the test: his entity in the list of players, his state and his pose.
#include "decima/scene_body.h"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene body: %s\n", why);
    std::exit(1);
}

template <std::size_t N>
void Put(std::array<std::byte, N>& data, std::size_t offset, const auto& value) {
    Check(offset + sizeof value <= N, "the fixture owns the field");
    std::memcpy(data.data() + offset, &value, sizeof value);
}

struct Game {
    static constexpr std::size_t kCount = 10;
    std::array<std::byte, 0x48> manager{};
    std::array<std::byte, 0x80> other{}, local_player{};
    std::array<void*, 2> players{other.data(), local_player.data()};
    void* slot = manager.data();
    std::array<std::byte, 0x5800> entity{};
    std::array<std::byte, 0x6208> parameters{};
    std::array<std::byte, 0x5A0> control{};
    std::array<std::byte, 0x240> model{};
    std::array<std::byte, 0x88> skeleton{};
    std::array<std::byte, 0x20 * kCount> joints{};
    std::array<std::byte, 0x30 * kCount> local{}, posed{};
    SceneBodyTables tables{reinterpret_cast<std::uintptr_t>(&slot), 0x10, 0x20, 0x30, {0x100, 0x200, 0x300}};
    SceneBodyReader reader;

    Game() {
        Put(manager, 0, tables.manager);
        Put(manager, 0x38, 2);
        Put(manager, 0x40, players.data());
        Put(other, 0x70, 1);
        Put(local_player, 0x48, entity.data());
        Put(entity, 0, tables.arms.player);
        Put(entity, 0xC8, model.data());
        Put(entity, 0x56C8, parameters.data());
        Put(entity, 0x5720, control.data());
        Put(entity, 0xE8, std::array{100., 200., 5.});  // turned a quarter to the left
        Put(entity, 0x100, std::array{core::Vec3{0, 1, 0}, core::Vec3{-1, 0, 0}, core::Vec3{0, 0, 1}});
        Put(parameters, 0, tables.parameters);
        Put(control, 0, tables.control);
        Put(model, 0, tables.arms.model);
        Put(model, 0x48, entity.data());
        const std::size_t slot0 = 0xD0;
        Put(model, slot0 + 0x20, skeleton.data());
        Put(model, slot0 + 0x28, std::int32_t{3});
        Put(model, slot0 + 0x30, local.data());
        Put(model, slot0 + 0x38, local.data() + local.size());
        Put(model, slot0 + 0x40, posed.data());
        Put(model, slot0 + 0x48, posed.data() + posed.size());
        Put(skeleton, 0, tables.arms.skeleton);
        Put(skeleton, 0x30, static_cast<std::int32_t>(kCount));
        Put(skeleton, 0x34, static_cast<std::int32_t>(kCount));
        Put(skeleton, 0x38, joints.data());
        const char* names[kCount]{"JNT_C_B_000_Root", "JNT_C_B_005_Spine", "JNT_L_B_001_Arm", "JNT_L_B_002_Arm", "JNT_L_B_003_Hand",
                                  "JNT_R_B_001_Arm", "JNT_R_B_002_Arm", "JNT_R_B_003_Hand", "JNT_C_B_007_Neck", "JNT_C_B_008_Head"};
        const std::int16_t parents[kCount]{-1, 0, 1, 2, 3, 1, 5, 6, 1, 8};
        const core::Vec3 at[kCount]{{0, 0, 0}, {0, 0, 1.3f}, {-.2f, 0, 1.45f}, {-.2f, 0, 1.2f}, {-.2f, 0, .95f},
                                    {.2f, 0, 1.45f}, {.2f, 0, 1.2f}, {.2f, 0, .95f}, {0, 0, 1.5f}, {0, .02f, 1.62f}};
        for (std::size_t i = 0; i < kCount; ++i) {
            Put(joints, i * 0x20 + 0x10, names[i]);
            Put(joints, i * 0x20 + 0x1C, parents[i]);
            Put(local, i * 0x30, core::Quat{});
            Put(local, i * 0x30 + 0x10, i ? at[i] - at[static_cast<std::size_t>(parents[i])] : at[0]);
            Put(local, i * 0x30 + 0x20, core::Vec3{1, 1, 1});
            Put(posed, i * 0x30, std::array<float, 12>{1, 0, 0, at[i].x, 0, 1, 0, at[i].y, 0, 0, 1, at[i].z});
        }
    }
};

}  // namespace

int main() {
    Game game;
    auto body = game.reader.Read(game.tables);
    Check(body && body->player == game.entity.data() && !body->bound && !body->hidden, "his entity, which no scene moves");
    Check(body->trunk.has_value(), "and where his head is");
    const auto& trunk = *body->trunk;
    Check(std::abs(trunk.head[0] - 99.98) < 1e-3 && std::abs(trunk.head[1] - 200) < 1e-3 && std::abs(trunk.head[2] - 6.62) < 1e-3, "in the world");
    Check(core::Dot(trunk.right, {0, 1, 0}) > .999f && core::Dot(trunk.ahead, {-1, 0, 0}) > .98f && core::Dot(trunk.up, {0, 0, 1}) > .98f, "with the way of his chest");
    Put(game.parameters, 0x6204, std::uint8_t{1});
    Put(game.control, 0x598, std::uint64_t{0x200000000});
    body = game.reader.Read(game.tables);
    Check(body && body->bound && body->hidden, "a scene that has him says so, and so does one that hides him");
    Put(game.parameters, 0, std::uintptr_t{0x21});
    body = game.reader.Read(game.tables);
    Check(body && !body->bound, "something else in that place is no word of it");
    Put(game.control, 0, std::uintptr_t{0x31});
    Put(game.control, 0x598, std::uint64_t{0});
    body = game.reader.Read(game.tables);
    Check(body && body->hidden, "and what cannot be read counts as hidden");
    const char* nobody = "JNT_C_X_008_Head";
    Put(game.joints, 9 * 0x20 + 0x10, nobody);
    SceneBodyReader fresh;
    body = fresh.Read(game.tables);
    Check(body && !body->trunk, "a skeleton without a head has no place for the eyes");
    Put(game.local_player, 0x70, 1);
    Check(!game.reader.Read(game.tables), "without a local player there is nothing");
    std::puts("scene body: all passed");
}
