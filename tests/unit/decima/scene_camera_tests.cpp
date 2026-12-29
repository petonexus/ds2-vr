// The camera that the game shows, over a stand-in of its list of views: slot, manager, views, rows of cameras, camera.
#include "decima/scene_camera.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene camera: %s\n", why);
    std::exit(1);
}

template <typename T>
void Put(std::byte* at, const T& value) { std::memcpy(at, &value, sizeof value); }

struct Game {
    std::array<std::byte, 16> code{};  // mov r9, [rip + ...], as the loop begins
    const std::byte* slot = nullptr;
    std::array<std::byte, 0xA2B0> manager{};
    std::array<const std::byte*, 2> views{};
    std::array<std::byte, 0x7D0> off{}, view{};
    std::array<std::byte, 2 * 0x90> rows{};
    std::array<std::byte, 0x600> player{}, scene{};

    Game() {
        Put(code.data() + 3, static_cast<std::int32_t>(reinterpret_cast<const std::byte*>(&slot) - (code.data() + 7)));
        slot = manager.data();
        Put(manager.data() + 0xA2A0, std::int32_t{2});
        Put(manager.data() + 0xA2A8, views.data());
        views = {off.data(), view.data()};
        Put(view.data() + 0x7C0, std::uint8_t{1});
        Put(view.data() + 0x768, std::int32_t{2});
        Put(view.data() + 0x770, rows.data());
        Put(rows.data(), player.data());
        Put(rows.data() + 0x90, scene.data());
        Lens(player, 60, .5f, 100);
        Lens(scene, 24, 1.25f, 3);
        Put(scene.data() + 0x501, std::uint8_t{1});
    }
    static void Lens(std::array<std::byte, 0x600>& camera, float field, float from, float to) {
        Put(camera.data() + 0x3D4, field);
        Put(camera.data() + 0x3FC, from);
        Put(camera.data() + 0x404, to);
    }
    std::optional<decima::TopCamera> Read() const { return decima::ReadTopCamera(code.data()); }
};

}  // namespace

int main() {
    const auto game = std::make_unique<Game>();
    auto top = game->Read();
    Check(top && top->scenes && top->focus && (*top->focus)[0] == 1.25f && (*top->focus)[1] == 3, "the last camera of the enabled view, a scene's, and its focus");

    Put(game->view.data() + 0x768, std::int32_t{1});
    top = game->Read();
    Check(top && !top->scenes && top->focus && (*top->focus)[0] == .5f, "with the scene gone it is the player's");
    Put(game->view.data() + 0x768, std::int32_t{2});

    for (const auto [from, to] : {std::array{3.f, 1.f}, std::array{0.f, 3.f}, std::array{std::numeric_limits<float>::quiet_NaN(), 3.f},
                                  std::array{1.f, std::numeric_limits<float>::infinity()}}) {
        Game::Lens(game->scene, 24, from, to);
        top = game->Read();
        Check(top && top->scenes && !top->focus, "a focus that makes no sense is none, and the camera is still a scene's");
    }
    for (const float field : {0.f, -24.f, 180.f, std::numeric_limits<float>::quiet_NaN()}) {
        Game::Lens(game->scene, field, 1.25f, 3);
        Check(!game->Read(), "what has no field of view is no camera");
    }
    Game::Lens(game->scene, 24, 1.25f, 3);
    Put(game->scene.data() + 0x501, std::uint8_t{0x40});
    Check(!game->Read(), "nor is one whose mark is neither yes nor no");

    Put(game->scene.data() + 0x501, std::uint8_t{1});
    Put(game->view.data() + 0x768, std::int32_t{0});
    Check(!game->Read(), "a view without a camera has nothing to say");
    Put(game->view.data() + 0x7C0, std::uint8_t{0});
    Check(!game->Read() && !decima::ReadTopCamera(nullptr), "nor has a game with no view, or whose place was not found");
    std::puts("scene camera: all passed");
}
