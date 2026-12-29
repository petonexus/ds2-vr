#include "ds2/steady_camera.h"

#include <cstdio>

int main() {
    decima::ViewFrustum player{};
    player.near_plane = 0.2f;
    player.far_plane = 1000;
    player.left = -0.2f;
    player.right = 0.2f;
    player.top = 0.084f;
    player.bottom = -0.084f;
    auto room = player;
    if (ds2::KeepLens(room, player, ds2::CameraUse::Native) || room != player) {
        std::fputs("cinema lens: a native interaction can use the same lens as the player\n", stderr);
        return 1;
    }
    for (const auto use : {ds2::CameraUse::Player, ds2::CameraUse::BoardTransition, ds2::CameraUse::Outside}) {
        if (!ds2::KeepLens(room, player, use) || room != player) {
            std::fputs("cinema lens: the matching player lens can resume\n", stderr);
            return 1;
        }
    }
    return 0;
}
