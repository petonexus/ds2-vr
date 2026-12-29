// What players install can neither be talked to nor swapped, and what development installs can: the same search finds it
// there, so a search that stopped working would be seen.
//   player_tests <the player's version.dll> <the development one>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

static std::string Read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::string player = Read(argv[1]), development = Read(argv[2]);
    const auto wide = [](const std::string& text) {
        std::string out;
        for (const char c : text) (out += c) += '\0';
        return out;
    };
    const std::pair<const char*, std::string> signs[] = {
        {"the pipe's name", wide("\\\\.\\pipe\\ds2vr-")},
        {"a call that makes a pipe", "CreateNamedPipeW"},
        {"manual pad commands", "give controls and milliseconds"},
        {"the variable that names a mod", wide("DS2VR_MOD")},
        {"the entry of a mod's DLL", "ds2vr_mod"},
    };
    for (const auto& [what, bytes] : signs) {
        const bool there = development.find(bytes) != std::string::npos, leaked = player.find(bytes) != std::string::npos;
        std::printf("%s: %s: development %d, player %d\n", there && !leaked ? "ok" : "FAIL", what, there, leaked);
        if (!there || leaked) return 1;
    }
    for (const auto* part : {"wrong XR session, stale or out-of-order sample", "camera activation was not confirmed"}) {
        if (player.find(part) == player.npos || development.find(part) == development.npos) {
            std::printf("FAIL: both hosts need the VR control path: %s\n", part);
            return 1;
        }
    }
    return player.empty() ? 1 : 0;
}
