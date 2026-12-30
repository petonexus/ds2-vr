#include "ds2/vr.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>

#include "core/ideas.h"
#include "core/json.h"
#include "decima/menu.h"
#include "decima/menus_left.h"
#include "decima/old_notices.h"
#include "ds2/arm_pace.h"
#include "ds2/board_turbo.h"
#include "ds2/dark_sign.h"
#include "ds2/find.h"
#include "ds2/forced_view.h"
#include "ds2/gamepad.h"
#include "ds2/guard_probe.h"
#include "ds2/gun_aim.h"
#include "ds2/gun_feel.h"
#include "ds2/hand_cargo.h"
#include "ds2/hidden_frames.h"
#include "ds2/listener.h"
#include "ds2/mirror_rest.h"
#include "ds2/near_people.h"
#include "ds2/notice_watch.h"
#include "ds2/picture_form.h"
#include "ds2/player_fit.h"
#include "ds2/prompt_watch.h"
#include "ds2/ride_pickup.h"
#include "ds2/room_view.h"
#include "ds2/rumble.h"
#include "ds2/scene_press.h"
#include "ds2/scene_self.h"
#include "ds2/scene_show.h"
#include "ds2/shoulder_sensor.h"
#include "ds2/steady_camera.h"
#include "ds2/steering.h"
#include "ds2/subtitles.h"
#include "ds2/turn_margin.h"
#include "ds2/view_probe.h"
#include "ds2/virtual_stock.h"
#include "ds2/vr_backdrop.h"
#include "ds2/weapon_guard.h"
#include "render/middle_ways.h"
#include "render/sbs_blit.h"
#include "ds2/vr_control.h"
#include "xr/body_feed.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;
ModCommand g_command = nullptr;
constinit VrControlSlot g_vr;
const std::atomic<double>* g_separation = nullptr;
void *g_menu_ui = nullptr, *g_menu_update = nullptr;
std::atomic<bool> g_exploring = false;
const std::atomic<double>* g_dark_sign{};         // `dark.sign`, 0 leaves the dark after a defeat as the game has it
const std::atomic<double>* g_gives_up_notices{};  // `notices.give_up`, 0 leaves them in line (issue 114)
std::atomic<const char*> g_screen = "";  // why the game is not in exploration

std::string Ask(const std::string& request) {
    thread_local std::string answer(65536, '\0');
    answer[0] = '\0';
    if (!g_command(request.c_str(), answer.data(), answer.size()) && g_host->ask) {
        g_host->ask(request.c_str(), answer.data(), answer.size());
    }
    return answer.c_str();
}

// What the player's hands did with cargo since the last frame of the session, as each is to feel it.
std::array<core::Tick, 2> CargoTicks() {
    const auto tick = [](CargoFeel feel) {
        switch (feel) {
        case CargoFeel::Taken: return core::kTaken;
        case CargoFeel::WouldStay: return core::kWouldStay;
        case CargoFeel::PutDown: return core::kPutDown;
        case CargoFeel::Stowed: return core::kStowed;
        case CargoFeel::Blocked: return core::kStowBlocked;
        case CargoFeel::None: break;
        }
        return core::Tick{};
    };
    const auto [left, right] = TakeCargoFeel();
    return {tick(left), tick(right)};
}

// The cargo's ticks, the gun's, a blow on the guard of the arms or of the weapon, a piece beside a ride, the heart in
// the dark after a defeat and, on the left wrist, the game's news: for each hand the one that goes first.
std::array<core::Tick, 2> FeltTicks(core::FireInput input) {
    const auto now = GetTickCount64();
    const bool guards = core::Ideas::On(core::Idea::Guard);
    const std::array all{CargoTicks(), GunTicks(input), guards ? TakeGuardTicks(now) : std::array<core::Tick, 2>{},
                         guards ? TakeWeaponGuardTicks(now) : std::array<core::Tick, 2>{}, TakeRidePickupTicks(now),
                         std::array{NoticeTick(now), core::Tick{}}, DarkTicks(*g_dark_sign != 0, now)};
    std::array<core::Tick, 2> felt{};
    for (const auto& one : all)
        for (std::size_t side = 0; side < 2; ++side) felt[side] = core::StrongerTick(felt[side], one[side]);
    return felt;
}

void OnPresented(live::Original<void(const live::Presented*)>& original, const live::Presented* picture) {
    original(picture);
    if (picture) ServeHudPicture(*picture);
    if (g_vr && picture) g_vr->session().Show(*picture);
}

}  // namespace

void StartVr(const live::Host& host, ModCommand command) {
    g_host = &host;
    g_command = command;
    StartHiddenFrames(host);
    void* shown = host.place(live::kPresented);
    if (!shown || !live::Hook<OnPresented>::Set(host, shown)) return;  // a host that shows no pictures
    // Establish the host value before the launcher picks a form. The first renderer hook then keeps that choice.
    HearPictureForm(&host);
    StartSteering(host, [] { return g_vr && g_vr->session().controls_available(); });
    StartArmPace(host);
    StartNearPeople(host);
    StartSceneSelf(host);
    StartSceneShow(host);
    StartScenePause(host);
    StartShoulderSensor(host);
    StartSubtitles(host);
    HookMirrors(host);
    g_menu_ui = host.place("DSUISplashScreenMenuFunction title UI load");
    g_menu_update = host.place("DSUIRootMenuController update");
    g_separation = host.value("eyes.separation", 1);
    virtual_stock = host.value("aim.stock", 0);
    VrBackdrop::test = host.value("backdrop.test", 0);
    VrSession::spotter_test = host.value("spotter.bearing", -1);
    render::SbsBlit::border = host.value("own.border", 1);
    g_dark_sign = host.value("dark.sign", 1);
    g_gives_up_notices = host.value("notices.give_up", 1);
    OwnFrames::place = host.value("own.place", 0);
    OwnFrames::past_late = host.value("own.past_late", 1);
    OwnFrames::hands = host.value("own.hands", 0);
    render::FrameWarp::ride = host.value("own.ride", 1);
    TurnMargin::own = host.value("own.margin", TurnMargin::kOwn);
    OwnFrames::beside = host.value("own.beside", 0);
    render::FrameWarp::quads = host.value("own.quads", render::FrameWarp::kQuads);
    TurnMargin::wide = host.value("own.wide", 0);
    render::MiddleWays::on_pixels = host.value("middle.on", 0);
    render::MiddleWays::eyes = host.value("middle.eyes", 0);
    render::MiddleWays::strength = host.value("middle.strength", 0);
    render::MiddleWays::plants = host.value("middle.plants", 1);
    render::MiddleWays::trees = host.value("middle.trees", 0);
    render::MiddleWays::lean = host.value("picture.lean", render::MiddleWays::kLean);
    VrRecord::always = host.value("record.window", 0);
    core::Ideas::Hear(host.value);
    PromptWatch::pick = host.value("prompts.pick", 0);
    xr::BodyFeed::lay_by_both = host.value("ladder.both", 1);
    xr::BodyFeed::lay_by_left = host.value("ladder.left", 1);
    xr::BodyFeed::top_by_pull = host.value("ladder.top", 1);
    g_knees = host.value("board.turbo", 1);
    const decima::ExitNotice exit(Find(host, decima::kExitConfirmed), Find(host, decima::kExitTest));
    g_vr.Start(host, VrPorts{
        .ask = Ask,
        .exploring = [] { return g_exploring.load(); },
        .exiting = [exit] { return exit.Posted(); },
        .showing = [](std::uint64_t now) { return GameEyes().Showing(now); },
        .scene = WantedScene,
        .on_screen = [] { return GameEyes().OnScreen(); },
        .drawn_head = [](std::int64_t qpc) { return GameHeads().Match(qpc); },
        .lens = SetEyeLens,
        .guard = [](void (*body)(void*), void* context) { return g_host->guard(body, context); },
        .separation = [] { return g_separation->load(); },
        .motors = TakeMotors,
        .felt = FeltTicks,
        .gear = WristGear,
        .shots = RecentShots,
        .vehicle_fades = VehicleFades,
        .screen = [] { return g_screen.load(); },
        .left = [] { return decima::MenusLeft(g_menu_ui); }, .drawn = [] { return decima::MenusDrawn(g_menu_ui); },
        .folder = host.folder ? std::filesystem::path(host.folder) : std::filesystem::path(),
        .log = [](const std::string& line) { g_host->log(line.c_str()); }});
}

void StopVr() {
    g_vr.Stop();
    StopHiddenFrames();
    StopDevices();
    StopRumble();
    StopListener();
    StopSteering();
    StopNearPeople();
    StopShoulderSensor();
    StopSubtitles();
    ForgetScene();
    g_exploring = false;
    PublishRoom({});
    RestMirrors(false, false, false, false);
    decima::LetRoom(false);
}

void SampleVrContext() {
    const bool on = g_vr && g_vr->session().on();
    // A session that ended by itself (the headset gone, a fault) is still "on" until it is asked off: the gamepad, the people
    // near the eyes and the player's room are let go at once, so the mouse and the game's own prompts work again.
    const bool running = on && g_vr->session().running();
    WantGamepad(running);
    SampleScene(*g_host, running, g_menu_ui, g_menu_update);
    const auto changes = TakeViewChanges();
    if (!changes.profile.empty()) g_host->log(changes.profile.c_str());
    if (changes.refused) g_host->log(changes.refused->Describe().c_str());
    if (changes.first_retry_ms)
        g_host->log(("VR: renewed first camera lease after " + std::to_string(*changes.first_retry_ms) + " ms").c_str());
    if (!on) {
        KeepBodyInSight(false);
        RestMirrors(false, false, false, PairHolds());
        decima::LetRoom(FollowRoomWay(false, {}, GetTickCount64()));
        PublishRoom(SampleRoom(false, false, GetTickCount64()).shown);  // forgets the place, so the next session waits for its camera
        return KeepPeopleInSight(false);
    }
    const DWORD error = GetLastError();
    FollowDevices(*g_host);
    FollowMotors(*g_host);
    FollowListener(*g_host);
    decima::LetRoom(FollowRoomWay(running && PlayerFit().On(core::FitKey::RoomEyes), decima::ReadInRoom(g_menu_ui, g_menu_update), GetTickCount64()));
    if (const auto lost = TakeRoomLoss(); !lost.empty()) g_host->log(lost.c_str());
    const auto clear = decima::ExplorationMenuClear(g_menu_ui, g_menu_update);
    static decima::OldNotices notices;
    if (const int old = clear && *g_gives_up_notices != 0 ? notices.Follow(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))) : 0)
        g_host->log(("VR: he is down, " + std::to_string(old) + " notices from before are given up, or the way back would wait for them").c_str());
    const bool menu_clear = clear == true;
    if (!menu_clear) CancelBoardReturn();
    const auto room = SampleRoom(running, menu_clear, GetTickCount64());
    // On the way back after a death he has no body, so nothing of him is drawn or held, but the eyes are his (issue 114).
    const bool outside = !menu_clear && InHisHands(g_menu_ui, g_menu_update);
    g_screen = outside ? "" : !clear ? "the state of the game's menu cannot be read" : !menu_clear ? *RoomFlat() ? RoomFlat() : "a menu or a scene of the game is open" :
               room.waits ? "the player's room changes places" : AnotherCamera() ? "the game owns the camera" : "";
    const bool own = menu_clear && !room.waits && !AnotherCamera(), exploring = own || outside;
    if (!exploring) g_exploring = false;
    PublishRoom(room.shown, room.acting);
    g_exploring = exploring;
    RestMirrors(running, exploring, room.shown.has_value(), PairHolds());
    KeepPeopleInSight(own && running);
    if (outside) NoteMarksCamera(GetTickCount64());  // the game marks his body there
    KeepBodyInSight(running && OutOfBody() && core::Ideas::On(core::Idea::BodyStays));
    SetLastError(error);
}

bool VrCommand(std::string_view request, char* answer, std::size_t size) {
    const bool panel = request == "panel" || request.starts_with("panel ");
    if (!panel && request != "vr" && !request.starts_with("vr ")) return false;
    const auto reply = !g_vr ? core::Json().Add("ok", false).Add("why", "this host does not show the game's pictures").Text()
                       : panel ? g_vr->session().PanelCommand(request)
                       : request == "vr trace" ? g_vr->session().TraceCommand({})
                       : request.starts_with("vr trace ") ? g_vr->session().TraceCommand(request.substr(9))
                       : request == "vr share" ? g_vr->session().ShareCommand({})
                       : request.starts_with("vr share ") ? g_vr->session().ShareCommand(request.substr(9))
                       : request.starts_with("vr eye-proof ") ? g_vr->session().EyeProofCommand(request.substr(13))
                               : g_vr->Command(request);
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

}  // namespace ds2
