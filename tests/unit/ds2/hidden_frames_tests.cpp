// The frames the game draws and keeps off the screen, over a stand-in of the two places of the game that decide it: the consumer
// of the views (0x25D3E6F to 0x25D3FA9) and the end of the frame (0x678067 to 0x67809F).
#include "ds2/hidden_frames.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

#include "decima/eye_records.h"
#include "decima/present_gate.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hidden frames: %s\n", why);
    std::exit(1);
}

template <typename T>
void Put(std::byte* at, const T& value) { std::memcpy(at, &value, sizeof value); }
template <typename T>
T Get(const std::byte* at) {
    T value;
    std::memcpy(&value, at, sizeof value);
    return value;
}

struct Game {
    std::array<std::byte, 64> code{};
    std::array<std::byte, 0xA00> renderer{};
    std::array<std::byte, 0x84A900> device{};
    std::array<std::byte, 0xA60> record{};
    std::byte* renderer_slot = renderer.data();
    std::byte* device_slot = device.data();
    std::uint8_t allowed = 1;
    int presented = 0;

    Game() {
        const auto name = [&](std::size_t operand, std::size_t end, const void* target) {
            Put(code.data() + operand, static_cast<std::int32_t>(static_cast<const std::byte*>(target) - (code.data() + end)));
        };
        name(3, 7, &allowed);
        name(10, 14, &renderer_slot);
        name(28, 32, &device_slot);
    }
    std::uint32_t frame() const { return Get<std::uint32_t>(device.data() + 0x84A868); }
    std::uint32_t hide() const { return Get<std::uint32_t>(renderer.data() + 0x90C); }

    void Consume(const decima::EyeSourceSet& set) {
        const auto requests = Get<std::uint16_t>(static_cast<const std::byte*>(set.records) + 4);
        if (hide()) Put(renderer.data() + 0x90C, hide() - 1);
        if (requests & 2) Put(renderer.data() + 0x90C, std::uint32_t{((requests >> 3) & 1u) + 1});
        Put(renderer.data() + 0x8F8, requests);
        Put(renderer.data() + 0x908, frame());
    }
    // One frame as the hook sees it. True when it reaches the screen.
    bool Draw(std::uint16_t requests, bool held, bool eyes = false) {
        Put(device.data() + 0x84A868, frame() + 1);
        Put(record.data() + 4, requests);
        const decima::EyeSourceSet single{1, 1, record.data(), 1, 0};
        decima::EyeRecords pair{};
        if (eyes) for (auto& eye : pair.records) eye.bytes = record;
        ds2::BeforeViews(&single, eyes ? &pair : nullptr, held);
        Consume(eyes ? pair.SourceSet() : single);
        ds2::AfterViews(renderer.data());
        Check(Get<std::uint16_t>(record.data() + 4) == requests, "the game's own record was changed");
        const bool shown = allowed && !(hide() && Get<std::uint32_t>(renderer.data() + 0x908) == frame());
        presented += shown;
        return shown;
    }
};

Game* g_game = nullptr;
std::string g_log;
bool g_missing = false;

live::Host MakeHost() {
    live::Host host{};
    host.log = [](const char* line) { g_log += std::string(line) + '\n'; };
    host.find = [](const char* name, const char*) -> void* {
        return !g_missing && name == decima::kPresentDecision.name ? g_game->code.data() : nullptr;
    };
    return host;
}

constexpr std::uint16_t kCut = 2, kLongCut = 2 | 8;

void CutsStayAsTheGameMakesThem(Game& game) {
    for (const bool eyes : {false, true}) {
        Check(game.Draw(0, true, eyes), "a plain frame is not shown");
        Check(!game.Draw(kCut, true, eyes) && game.Draw(0, true, eyes), "a cut does not hide its one frame");
        Check(!game.Draw(kLongCut, true, eyes) && !game.Draw(0, true, eyes) && game.Draw(0, true, eyes), "a long cut does not hide its two");
        for (unsigned i = 0; i < ds2::HiddenRun::kCut; ++i) Check(!game.Draw(kCut, true, eyes), "a change of camera was shown half way");
        Check(game.Draw(0, true, eyes), "the frame after a change of camera is not shown");
    }
    Check(g_log.empty(), "an ordinary cut was reported");
}

// The ship: 14 seconds at 54 frames a second, each asking for a cut.
void FirstPersonIsNeverLeftWithoutPictures(Game& game) {
    for (const auto requests : {kCut, kLongCut}) for (const bool eyes : {false, true}) {
        g_log.clear();
        int hidden = 0;
        for (int i = 0; i < 14 * 54; ++i) hidden += !game.Draw(requests, true, eyes);
        Check(hidden == static_cast<int>(ds2::HiddenRun::kCut), "the headset kept one picture while the game went on drawing");
        Check(g_log.find("Requests ") != std::string::npos && g_log.find("Requests ") == g_log.rfind("Requests "),
              "the log does not say once who asked");
        while (!game.Draw(0, true, eyes)) {}
        Check(g_log.find("stopped hiding") != std::string::npos, "the log does not say when it ended");
        Check(!game.Draw(kCut, true, eyes), "the next cut is not the game's again");
        Check(game.Draw(0, true, eyes), "the frame after the next cut is not shown");
    }
}

void ThePairLosesItsCut(Game& game) {
    for (unsigned i = 0; i <= ds2::HiddenRun::kCut; ++i) game.Draw(kLongCut, true, true);
    Check(Get<std::uint16_t>(game.renderer.data() + 0x8F8) == 0, "the eyes still start over on every frame");
    game.Draw(0, true, true);
}

void NothingChangesWithoutFirstPerson(Game& game) {
    for (int i = 0; i < 200; ++i) Check(!game.Draw(kCut, false), "a frame of the flat game was shown against the game's wish");
    Check(!game.Draw(kCut, true), "the flat frames counted for first person");
    game.Draw(0, true);
}

void MenusOpenedAndClosedQuickly(Game& game) {
    for (int i = 0; i < 10; ++i) {
        for (int frame = 0; frame < 3; ++frame) game.Draw(frame == 0 ? kCut : 0, false);  // the menu
        const int before = game.presented;
        for (int frame = 0; frame < 60; ++frame) game.Draw(kCut, true, frame > 20);  // the return, asking all along
        Check(game.presented - before == 60 - static_cast<int>(ds2::HiddenRun::kCut), "a quick menu left first person without pictures");
    }
    game.Draw(0, true);
}

void OnlyTheGamesOwnStateIsWritten(Game& game) {
    std::array<std::byte, 0xA00> other{};
    Put(other.data() + 0x90C, std::uint32_t{1});
    for (int i = 0; i < 50; ++i) {
        ds2::BeforeViews(nullptr, nullptr, true);
        ds2::AfterViews(other.data());
    }
    Check(Get<std::uint32_t>(other.data() + 0x90C) == 1, "another renderer was written");
    game.allowed = 0;
    for (int i = 0; i < 50; ++i) Check(!game.Draw(0, true), "the stand-in shows a frame with every present off");
    game.allowed = 1;
    Check(g_log.find("presents off") != std::string::npos, "presents that are off are not named");
    game.Draw(0, true);
    // A count that no cut makes belongs to something else.
    for (int i = 0; i < 50; ++i) {
        Put(game.renderer.data() + 0x90C, std::uint32_t{100});
        Check(!game.Draw(0, true) && game.hide() == 99, "an unknown count was written");
    }
    Put(game.renderer.data() + 0x90C, std::uint32_t{0});
    game.Draw(0, true);
}

}  // namespace

int main() {
    auto game = std::make_unique<Game>();
    g_game = game.get();
    const auto host = MakeHost();
    ds2::StartHiddenFrames(host);
    CutsStayAsTheGameMakesThem(*game);
    FirstPersonIsNeverLeftWithoutPictures(*game);
    ThePairLosesItsCut(*game);
    NothingChangesWithoutFirstPerson(*game);
    MenusOpenedAndClosedQuickly(*game);
    OnlyTheGamesOwnStateIsWritten(*game);
    Check(ds2::HiddenFramesReport().find("\"watching\": true") != std::string::npos, "the status does not say it is watching");
    ds2::StartHiddenFrames(host);
    for (const bool held : {true, false}) game->Draw(kCut, held), game->Draw(kLongCut, held), game->Draw(0, held), game->Draw(0, held);
    Check(ds2::HiddenFramesReport().find("\"cut_frames\": 4") != std::string::npos, "the frames with a cut are not counted, held or not");
    ds2::StopHiddenFrames();

    g_missing = true;
    ds2::StartHiddenFrames(host);
    for (int i = 0; i < 50; ++i) Check(!game->Draw(kCut, true, true), "something was written in a build without the signature");
    Check(ds2::HiddenFramesReport().find("\"watching\": false") != std::string::npos, "the status claims to watch");
    ds2::StopHiddenFrames();
    return 0;
}
