#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/fit.h"
#include "files.h"

namespace player {

enum class Startup { Window, Verify, Invalid };

constexpr Startup StartFor(std::wstring_view arguments) {
    constexpr auto space = L" \t\r\n";
    const auto first = arguments.find_first_not_of(space);
    if (first == arguments.npos) return Startup::Window;
    const auto option = arguments.substr(first, arguments.find_last_not_of(space) - first + 1);
    if (option == L"--verify-package" || option == L"\"--verify-package\"") return Startup::Verify;
    return Startup::Invalid;
}

struct Card {
    std::string name;
    std::uint64_t mb = 0;
    bool nvidia = false, amd = false;
};
fs::path Data();
fs::path Desktop();
SteamInstall SteamGame();
fs::path ChooseFolder();
std::vector<fs::path> ImplicitLayers();
std::string_view ExternalOfxr(const Files& files);
bool Running();
fs::path RunningImage(std::string& started);
void StartSteam(const fs::path& game, bool require_fresh);
bool Runtime();
bool Simulator();
Card DisplayCard();
std::string Dlss(const fs::path& game);
std::string_view Asset(int id);
std::string Page(std::string_view key, core::UiLanguage language = core::UiLanguage::English);
std::string Controls(core::UiLanguage language);

class App {
public:
    App(Files files, Card card, std::function<std::uint64_t()> clock = {});
    core::UiLanguage Language() const { return Profile().language(); }
    std::string Action(std::string_view request, const Progress& progress = {});

private:
    enum class LaunchWatch { Idle, Pending, Observed, TimedOut };
    struct Activity {
        bool running, detected, opening, unavailable, timeout, ended;
        std::string started;
        Last Session(const fs::path& home) const;
    };
    Activity CheckActivity();
    std::string State(std::optional<SaveData> copied = {}, bool confirm_install = false);
    core::Fit Profile(std::string* revision = nullptr, bool* legacy = nullptr) const;
    Files files_;
    Card card_;
    std::string shown_fault_;
    std::optional<std::string> shown_receipt_;
    std::uint64_t fault_revision_ = 0;
    std::function<std::uint64_t()> clock_;
    std::string measure_page_;
    std::uint64_t measure_issued_ = 0;
    bool measure_game_closed_ = false;
    LaunchWatch launch_watch_ = LaunchWatch::Idle;
    bool path_recovered_ = false;
    std::uint64_t game_revision_ = 0;
};

void Serve(App& app, const std::function<void(const std::wstring&)>& open, const std::function<bool()>& closing = {});

}  // namespace player
