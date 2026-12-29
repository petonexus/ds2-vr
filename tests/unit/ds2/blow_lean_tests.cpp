// A punch thrown by a player who leans, against a stand-in for the game's last test before a plain blow (0x1120420): from half
// of the limit on it refuses the blow and asks for a slip.
#include "ds2/fist_contact.h"

#include <windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

#include "core/live.h"
#include "ds2/fist_blows.h"

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "blow lean: %s\n", why.c_str());
    std::exit(1);
}

struct Game {
    alignas(8) std::array<std::byte, 0x6000> entity{};
    alignas(8) std::array<std::byte, 0x2000> parameters{};
    alignas(8) std::array<std::byte, 0x280> object{};
    unsigned asked = 0, slips = 0;

    Game() {
        const auto table = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + 0x3245590;
        Put(entity, 0x56C8, parameters.data());
        Put(parameters, 0, table);
        Put(parameters, 0x12A0, object.data());
    }
    void Put(auto& bytes, std::size_t at, const auto& value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    void Lean(float lean) { Put(object, 0x48, lean); }
    float Lean() const {
        float lean = 0;
        std::memcpy(&lean, object.data() + 0x48, sizeof lean);
        return lean;
    }
    bool Presses(float moves_to = 0) {
        return ds2::AskForBlow(entity.data(), [&] {
            ++asked;
            const bool stands = !(std::abs(Lean()) >= .5f);
            if (!stands) ++slips;
            if (moves_to) Lean(moves_to);
            return stands;
        });
    }
};

void Throw() {
    const live::Host host{};
    char answer[512] = "";
    Check(ds2::FistCommand(host, "fists right", answer, sizeof answer), "the headset says that the right hand strikes");
}

}  // namespace

int main() {
    SetEnvironmentVariableW(L"DS2VR_CRATE_BLOW", nullptr);
    Check(ds2::CrateBlowAtFirst() == 1, "every opening starts with the blow of a crate that hits as it touches somebody");
    SetEnvironmentVariableW(L"DS2VR_CRATE_BLOW", L"0");
    Check(ds2::CrateBlowAtFirst() == 0, "and one that asks for it with the game's own");
    SetEnvironmentVariableW(L"DS2VR_PUNCH_SINGLE", nullptr);
    Check(ds2::SinglePunchAtFirst() == 1, "each punch has a blow of its own");
    SetEnvironmentVariableW(L"DS2VR_PUNCH_SINGLE", L"0");
    Check(ds2::SinglePunchAtFirst() == 0, "or the game's row of blows, for an opening that asks for it");
    const auto lends = [](const wchar_t* how) { return SetEnvironmentVariableW(L"DS2VR_PUNCH_LEND", how), ds2::LendsAtFirst(); };
    Check(lends(nullptr) == 2 && lends(L"3") == 2 && lends(L"0") == 0 && lends(L"1") == 1, "every fist has a blow lent, or none or only while a hit holds him for an opening that asks for it");
    const auto waits = [](const wchar_t* ms) { return SetEnvironmentVariableW(L"DS2VR_PUNCH_HURT_MS", ms), ds2::HitWaitAtFirst(); };
    Check(waits(nullptr) == core::ThrownFist::kHurtMs && waits(L"") == core::ThrownFist::kHurtMs && waits(L"off") == core::ThrownFist::kHurtMs, "a punch waits for the end of a hit");
    Check(waits(L"0") == 0 && waits(L"900") == 900, "or not, or as long as the opening asks for");

    static Game game;
    game.Lean(.8f);
    Check(!game.Presses() && game.slips == 1 && game.Lean() == .8f, "a plain press keeps the game's own rule");

    Throw();
    for (const float lean : {.8f, -.8f, .5f, -1.f, 1.f}) {
        game.Lean(lean), game.asked = game.slips = 0;
        Check(game.Presses() && game.asked == 1, "a punch of a player who leans by " + std::to_string(lean) + " begins a blow");
        Check(!game.slips && game.Lean() == lean, "no slip is asked for, and the lean is his own again");
    }
    game.Lean(.3f);
    Check(game.Presses() && game.Lean() == .3f, "one who stands well is left alone");
    game.Lean(.8f);
    Check(game.Presses(.6f) && game.Lean() == .6f, "a lean that the game works out meanwhile stays");
    game.Lean(std::numeric_limits<float>::quiet_NaN());
    Check(game.Presses() && std::isnan(game.Lean()), "what is no lean is not touched");

    game.Lean(.8f);
    game.Put(game.parameters, 0, std::uintptr_t{0});
    Check(!game.Presses() && game.Lean() == .8f, "nor are the parameters of another build");
    game.asked = 0;
    Check(ds2::AskForBlow(nullptr, [&] { ++game.asked; return true; }) && game.asked == 1, "no player, and the game is still asked");

    ds2::StopFists();
    ds2::FistBlows blows;
    std::string line;
    blows.Answer(5000, 1, line);
    Check(blows.Thrown(5000) && blows.Thrown(5450) && !blows.Thrown(5451), "for as long as the fist is out");
    blows.Leans(-.62f), blows.Leans(.1f);
    blows.Answer(6100, {}, line);
    Check(line.find("\"lean_pct\": 62") != line.npos, "the log says how far he leaned: " + line);
    std::puts("blow lean: all passed");
}
