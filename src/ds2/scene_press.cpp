#include "ds2/scene_press.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>

#include "decima/scene_pause.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

std::mutex g_lock;
ScenePress g_press;
const std::atomic<double>*g_only_menu = nullptr, *g_tell_no_pause = nullptr;
std::atomic<bool> g_running = false;
std::atomic<std::uint64_t> g_refused_at = 0;
std::atomic<unsigned> g_backs = 0;  // times that the back button was kept from a part to skip

std::uintptr_t Image() { return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)); }

void OnSkipEvent(live::Original<decima::UpdateSkipEvent>& original, void* event, float seconds) {
    const decima::BackAside aside(g_running && *g_only_menu != 0 ? decima::JustPressed(Image()) : nullptr);
    if (aside.took()) ++g_backs;
    original(event, seconds);
}

}  // namespace

void ScenePress::Hand(const Button& button, std::uint64_t now) {
    const auto known = button_.Follow(button.down, button.lost, now);
    const bool begins = known.down && !down_, ends = !known.down && down_, gives = button.given && !given_;
    down_ = known.down, given_ = button.given;
    if (begins) {
        if (press_) Tell("the next press came before anything else");
        began_ = now, spoken_ = false;
        if (button.scene) press_ = Press{.began = now};
    }
    if (ends && press_ && !press_->ended) press_->ended = now, press_->lost = known.gone;
    if (!gives) return;
    // core::MenuPress gives the hand's press in the frame that ends it, or while it is held. Any other is the finger's.
    const bool watch = !known.down && !ends;
    if (press_ && !press_->given && !watch) {
        press_->given = now;
    } else if (button.scene && (watch || !spoken_)) {
        if (press_) Tell("the next press came before anything else");
        press_ = Press{.began = watch ? now : began_, .ended = known.down ? 0 : now, .given = now, .watch = watch};
    }
}

std::optional<std::string> ScenePress::Follow(const Game& game, std::uint64_t now) {
    const bool was_paused = std::exchange(paused_, game.paused);
    const auto was_down = std::exchange(menu_down_, game.menu_down);
    if (press_) {
        auto& press = *press_;
        // The two threads read the clock apart, so a press can be a moment younger than this frame.
        const auto since = [now](std::uint64_t then) { return now > then ? now - then : 0; };
        if (!game.paused && game.offered && !press.let_go && !(press.given && since(press.given) >= kGiveMs)) press.offered = game.offered;
        if (press.read && !press.let_go && game.menu_down == false) press.let_go = now;
        if (press.given && !press.read) {
            // One that was down before is an older press.
            if (game.menu_down == true && was_down == false) press.read = now;
            else if (!game.menu_down || (!was_down && *game.menu_down)) press.blind = true;
        }
        if (game.scene && game.cutscene && !game.paused && !press.refused && press.let_go && press.offered == false && since(press.let_go) >= kRefusedMs)
            press.refused = true, refused_at_ = now;
        if (game.paused && was_paused) Tell("the pause was open already");
        else if (game.paused) Tell(press.given ? "the pause came " + std::to_string(since(press.given)) + " ms after it was given" : "the pause came without it");
        else if (!game.scene) Tell("the scene ended first");
        else if (press.given && since(press.given) >= kWaitMs) Tell("nothing came of it in 3 s");
        else if (!press.given && press.ended && since(press.ended) >= kGiveMs) Tell("the mod kept it");
    }
    if (told_.empty()) return {};
    auto line = std::move(told_.front());
    told_.pop_front();
    return line;
}

void ScenePress::Tell(const std::string& end) {
    const auto press = *std::exchange(press_, std::nullopt);
    if (!press.watch) spoken_ = true;
    const auto after = [&press](std::uint64_t then) { return static_cast<unsigned long long>(then > press.given ? then - press.given : 0); };
    char held[64] = "still held", read[96] = "not given to the game";
    if (press.watch) std::snprintf(held, sizeof held, "by a finger on the watch");
    else if (press.ended) std::snprintf(held, sizeof held, "held %llu ms%s", static_cast<unsigned long long>(press.ended - press.began), press.lost ? " until the headset lost it" : "");
    if (press.let_go) std::snprintf(read, sizeof read, "the game saw it down after %llu ms and up after %llu ms", after(press.read), after(press.let_go));
    else if (press.read) std::snprintf(read, sizeof read, "the game saw it down after %llu ms and not up", after(press.read));
    else if (press.given) std::snprintf(read, sizeof read, "%s", press.blind ? "given, and whether the game saw it is not known" : "given, and the game saw no press");
    told_.push_back(std::string("VR: the menu button in a scene, ") + held + ", " + read + ", " +
                    (!press.offered ? "whether a part to skip ran is not known" : *press.offered ? "a part to skip ran" : "no part to skip ran") + ": " + end);
}

void StartScenePause(const live::Host& host) {
    g_only_menu = host.value("scene.only_menu", 1);
    g_tell_no_pause = host.value("scene.tell_no_pause", 1);
    void* update = Find(host, decima::kUpdateSkipEvent);
    if (!update || !live::Hook<OnSkipEvent>::Set(host, update)) host.log("the back button goes on pausing the scenes: the game's update of a part to skip was not found");
}

void NoteSceneButton(const ScenePress::Button& button, std::uint64_t now) {
    const std::lock_guard lock(g_lock);
    g_press.Hand(button, now);
}

void SampleScenePause(const live::Host& host, bool running, bool scene, bool paused, bool cutscene, std::uint64_t now) {
    g_running = running;
    const auto game = scene ? decima::ReadScenePause(Image()) : decima::ScenePause{};
    const auto [line, refused_at] = [&] {
        const std::lock_guard lock(g_lock);
        auto told = g_press.Follow({.scene = scene, .paused = paused, .cutscene = cutscene, .menu_down = game.menu_down, .offered = game.offered}, now);
        return std::pair(std::move(told), g_press.refused_at());
    }();
    if (line) host.log(line->c_str());
    if (g_refused_at.exchange(refused_at) != refused_at && *g_tell_no_pause != 0) host.log("VR: this scene has no pause, and a card tells him so");
    static std::uint64_t told_at = 0;
    if (g_backs && now - told_at >= 3000) {
        told_at = now;
        host.log(("VR: the back button was kept from the pause of a scene, times: " + std::to_string(g_backs.exchange(0))).c_str());
    }
}

std::uint64_t SceneRefusedPauseAt() noexcept { return g_tell_no_pause && *g_tell_no_pause != 0 ? g_refused_at.load() : 0; }

}  // namespace ds2
