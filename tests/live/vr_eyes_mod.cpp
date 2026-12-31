// The stand-in alone loads this DLL. It runs the mod's own VR session and its own commands (src/ds2/vr_control.h) over
// ports that stand for the game: the stand-in has no first person, no menus and no renderer that draws two eyes, so the
// test says what the picture is (a pair, a flat one, one in change), this mod answers what the session asks of the game
// the way the game's own commands do, and `heard` tells what the session sent, for the test to compare.
//   VR_EYES_REFUSES builds the version that does not start.
#include <windows.h>
#include <DirectXPackedVector.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/frame_heads.h"
#include "core/json.h"
#include "core/live.h"
#include "decima/input_devices.h"
#include "ds2/gamepad.h"
#include "ds2/hook_time.h"
#include "ds2/pair_guides.h"
#include "ds2/room_view.h"
#include "ds2/vr_control.h"
#include "game.h"
#include "live_contract.h"
#include "render/gpu_work.h"
#include "render/sky_motion.h"
#include "scene_chart.h"

namespace {

const live::Host* g_host = nullptr;
constinit ds2::VrControlSlot g_vr;
fixture::SceneChart g_chart;
std::atomic<ds2::Drawn> g_showing = ds2::Drawn::Pair;
std::atomic<bool> g_fault = false;
std::atomic<core::Motors> g_motors{};  // what the game asks of its gamepad
std::atomic<int> g_cargo = 0;  // what the right hand did with a piece, until the session takes it: 1 taken, 2 stowed
std::atomic<std::uint64_t> g_longest_us = 0, g_shown = 0, g_show_us = 0;  // `Show`, on the game's thread: longest, count, total
std::atomic<std::int32_t> g_leases = 0;
HMODULE g_layer = nullptr;  // a module the test brought into the process, as the OpenXR loader brings in an API layer
int* volatile g_nowhere = nullptr;
std::atomic<HANDLE> g_exit_witness = nullptr;
std::atomic<bool> g_process_exit = false, g_in_menu = false, g_quit = false;

// The game's input manager, as far as the mod uses it: its table locks a player to a device, and each player has the device
// used last. A mouse that moves makes the keyboard the last one unless the gamepad is locked, and with the keyboard last the
// game asks nothing of its gamepad's motors. The player started the game with the mouse.
struct Devices {
    alignas(8) std::array<std::byte, decima::kPlayerDevices + decima::kPlayers * decima::kPlayerDevicesApart> bytes{};
    std::array<void*, decima::kLockDeviceSlot / sizeof(void*) + 1> table{};
    decima::InputManager* global = nullptr;
    std::array<unsigned char, 7> load{0x48, 0x8B, 0x0D};  // mov rcx, [rip + to the global]
    std::atomic<bool> mouse = false, muted = false;
} g_devices;

decima::PlayerDevices& Player(int player) { return *decima::DevicesOf(g_devices.global, player); }

void LockDevice(decima::InputManager*, int player, decima::Device lock) {
    Player(player).lock = lock;
    if (lock != decima::Device::Free) Player(player).last = lock;
}

// The game's own, once a frame.
__declspec(noinline) std::uint8_t UpdateDevices(int player) {
    if (g_devices.mouse.exchange(false) && Player(player).lock != decima::Device::Gamepad) Player(player).last = decima::Device::Keyboard;
    g_devices.muted = Player(player).last == decima::Device::Keyboard;
    return g_devices.muted;
}
decltype(&UpdateDevices) volatile g_update_devices = &UpdateDevices;

ds2::DevicePlaces MakeDevices() {
    g_devices.global = reinterpret_cast<decima::InputManager*>(g_devices.bytes.data());
    g_devices.table[decima::kLockDeviceSlot / sizeof(void*)] = reinterpret_cast<void*>(&LockDevice);
    void* table = g_devices.table.data();
    std::memcpy(g_devices.bytes.data(), &table, sizeof table);
    Player(0).last = decima::Device::Keyboard;
    const auto to = reinterpret_cast<std::intptr_t>(&g_devices.global) - reinterpret_cast<std::intptr_t>(g_devices.load.data() + 7);
    const auto displacement = static_cast<std::int32_t>(to);
    std::memcpy(g_devices.load.data() + 3, &displacement, sizeof displacement);
    return {reinterpret_cast<void*>(&UpdateDevices), g_devices.load.data(), reinterpret_cast<void*>(&LockDevice)};
}

// What the session sent last. The test reads it from another thread.
struct Heard {
    std::mutex lock;
    std::string head, arms, pad;
    std::optional<ds2::EyeLens> lens;
    std::uint64_t lenses = 0, heads = 0, hands = 0, pads = 0, ends = 0;
    std::map<std::uint64_t, std::string> rotations;  // of the heads sent lately, by serial
    std::uint64_t shown_head = 0;  // the serial of the head the last picture handed to the session was drawn with
} g_heard;

// The game draws each frame with the newest head it was sent, and its pictures say which one. `held` keeps the session at
// the picture it has, while the headset goes on turning.
core::FrameHeads g_frames([] {
    LARGE_INTEGER rate{};
    QueryPerformanceFrequency(&rate);
    return rate.QuadPart;
}());
std::atomic<bool> g_held = false;
std::atomic<unsigned> g_every = 1, g_presented = 0;  // only one picture in `g_every` reaches the session: a slower game

// One call of D3D12 that the card refuses, made by any thread but the one that shows the pictures.
class RefusedCall {
public:
    // `slot`: of the method, in the table that `object` shares with all of its kind.
    void Arm(void* object, std::size_t slot, void* refusal) {
        if (at_) return;  // the last one still waits for its call
        at_ = *static_cast<void***>(object) + slot;
        was_ = *at_;
        Write(refusal);
    }
    void* was() const { return was_; }
    void Forget() { if (at_ && was_) Write(was_), at_ = nullptr; }

private:
    void Write(void* method) {
        DWORD before = 0;
        VirtualProtect(at_, sizeof(void*), PAGE_READWRITE, &before);
        InterlockedExchangePointer(at_, method);
        VirtualProtect(at_, sizeof(void*), before, &before);
    }
    void** at_ = nullptr;
    void* was_ = nullptr;
} g_no_queue, g_no_list, g_no_shader;
std::string Ok();
std::string Refuse(const char* why);
std::atomic<DWORD> g_shows = 0;            // the thread that shows the pictures
std::atomic<ID3D12Device*> g_card = nullptr;

HRESULT STDMETHODCALLTYPE NoQueue(ID3D12Device*, const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**) {
    g_no_queue.Forget();
    return E_FAIL;
}
HRESULT STDMETHODCALLTYPE NoList(ID3D12GraphicsCommandList* list) {
    const auto close = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*)>(g_no_list.was());
    if (GetCurrentThreadId() == g_shows) return close(list);
    g_no_list.Forget();
    close(list);
    return E_FAIL;
}
HRESULT STDMETHODCALLTYPE NoShader(ID3D12Device* card, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID iid, void** out) {
    const auto make = reinterpret_cast<decltype(&NoShader)>(g_no_shader.was());
    if (GetCurrentThreadId() == g_shows) return make(card, desc, iid, out);
    g_no_shader.Forget();
    return E_FAIL;
}
std::string RefuseCall(std::string_view what) {
    auto* const card = g_card.load();
    if (what == "shader" && card) return g_no_shader.Arm(card, 11, reinterpret_cast<void*>(&NoShader)), Ok();
    if (what == "queue" && card) return g_no_queue.Arm(card, 8, reinterpret_cast<void*>(&NoQueue)), Ok();
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> memory;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    if (what != "list" || !card || FAILED(card->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&memory))) ||
        FAILED(card->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, memory.Get(), nullptr, IID_PPV_ARGS(&list))) ||
        FAILED(list->Close())) return Refuse("nothing to refuse");
    return g_no_list.Arm(list.Get(), 9, reinterpret_cast<void*>(&NoList)), Ok();
}

// The depth and the motion that the game gives DLSS, for the stand-in's white block (--ofxr-motion): everything is a metre away
// and moves as the block does since the last picture that the session got.
class Guides {
public:
    std::atomic<bool> on = false;

    std::uint64_t Give(const live::Presented& picture) {
        if (!on) return 0;
        const auto frame = Frame();
        const auto step = [](std::uint64_t n) { return static_cast<int>(n / 2 % 48 <= 24 ? n / 2 % 48 : 48 - n / 2 % 48); };
        const float came = 16.f / 640 * static_cast<float>(step(frame) - step(last_));  // a share of the eye's picture
        last_ = frame;
        if (!Ready(picture)) return 0;
        std::string why;
        ++draw_;
        work_->Run([&](ID3D12GraphicsCommandList* list) {
            Change(list, vectors_.Get(), kRead, D3D12_RESOURCE_STATE_RENDER_TARGET);
            Change(list, depth_.Get(), kRead, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            // The right eye's record spans both halves of the picture, so its vectors are half as long.
            for (const LONG eye : {0l, 1l}) {
                constexpr LONG kWide = kEye, kHigh = kHeight;
                const D3D12_RECT half{eye * kWide, 0, (eye + 1) * kWide, kHigh};
                const float moved[]{came * (eye ? 1.f : 2.f), 0, 0, 0};
                list->ClearRenderTargetView(targets_->GetCPUDescriptorHandleForHeapStart(), moved, 1, &half);
            }
            list->ClearDepthStencilView(depths_->GetCPUDescriptorHandleForHeapStart(), D3D12_CLEAR_FLAG_DEPTH, kNear, 0, 0, nullptr);
            Change(list, vectors_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, kRead);
            Change(list, depth_.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, kRead);
            const render::EyePlace right{kEye, kEye, kHeight};
            auto* const own = render::EyeInput(vectors_.Get(), right, why);
            decima::sky::Transfer way{};
            for (std::size_t eye = 0; eye < 2; ++eye) {
                for (std::size_t row = 0; row < 3; ++row) way.rows[eye * 12 + row * 4 + row] = 1;
                way.views[eye] = {{-1, 1, -1, 1}, {-1, 1, -1, 1}, kNear};
            }
            way.serial = static_cast<std::uint32_t>(draw_);
            const auto* const kept = ds2::GamePairGuides().Place(vectors_.Get(), right, draw_);
            if (!own || !kept || !render::SkyMotion(list, right, {own, vectors_.Get(), kRead}, depth_.Get(), kRead, {way.rows, way.closer, way.serial}, true, why, kept)) return;
            ds2::GamePairGuides().Keep(way, draw_);
        }, why);
        if (!why.empty() && !std::exchange(told_, true)) g_host->log(("fixture: no motion: " + why).c_str());
        return draw_;
    }
    void Release() { work_.reset(); ds2::GamePairGuides().Forget(); }

private:
    static constexpr UINT kEye = 768, kHeight = 864;
    static constexpr float kNear = .05f;
    static constexpr auto kRead = static_cast<D3D12_RESOURCE_STATES>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    static void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* what, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition = {what, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &barrier);
    }
    // The number of the frame that the stand-in is about to count.
    static std::uint64_t Frame() {
        static const auto* const state = [] {
            const HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, fakegame::StateName(GetCurrentProcessId()).c_str());
            return map ? static_cast<const fakegame::State*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(fakegame::State))) : nullptr;
        }();
        return state ? state->frames.load() : 0;
    }
    bool Ready(const live::Presented& picture) {
        if (work_) return true;
        std::string error;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kEye * 2, kHeight, 1, 1, DXGI_FORMAT_R16G16_FLOAT, {1, 0},
                                 D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        auto* const device = picture.device;
        bool made = SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, kRead, nullptr, IID_PPV_ARGS(&vectors_)));
        desc.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        made = made && SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, kRead, nullptr, IID_PPV_ARGS(&depth_)));
        const D3D12_DESCRIPTOR_HEAP_DESC colour{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1}, deep{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
        made = made && SUCCEEDED(device->CreateDescriptorHeap(&colour, IID_PPV_ARGS(&targets_))) &&
               SUCCEEDED(device->CreateDescriptorHeap(&deep, IID_PPV_ARGS(&depths_)));
        if (!made) return false;
        device->CreateRenderTargetView(vectors_.Get(), nullptr, targets_->GetCPUDescriptorHandleForHeapStart());
        const D3D12_DEPTH_STENCIL_VIEW_DESC view{DXGI_FORMAT_D32_FLOAT_S8X24_UINT, D3D12_DSV_DIMENSION_TEXTURE2D};
        device->CreateDepthStencilView(depth_.Get(), &view, depths_->GetCPUDescriptorHandleForHeapStart());
        work_ = render::GpuWork::Create(device, picture.queue, error);
        return work_ != nullptr;
    }

    Microsoft::WRL::ComPtr<ID3D12Resource> vectors_, depth_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> targets_, depths_;
    std::unique_ptr<render::GpuWork> work_;
    std::uint64_t draw_ = 0, last_ = 0;
    bool told_ = false;
} g_guides;
std::uint64_t g_draw = 0;  // of the picture that is being handed to the session, or 0

std::int64_t Qpc() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// The serial of "ID TICK SERIAL ..." and the rest of the line after it.
std::pair<std::uint64_t, std::string_view> SerialOf(std::string_view sample) {
    for (int skip = 0; skip < 2; ++skip) sample.remove_prefix(std::min(sample.size(), sample.find(' ') + 1));
    std::uint64_t serial = 0;
    const auto end = std::from_chars(sample.data(), sample.data() + sample.size(), serial).ptr;
    return {serial, sample.substr(static_cast<std::size_t>(end - sample.data()))};
}

std::string Ok() { return core::Json().Add("ok", true).Text(); }
std::string Refuse(const char* why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

enum class RoomTrial { Off, Missing, Stale, Expired, Incompatible, Builder };

// What the game keeps of its camera and its renderer, as it answers the session. It gives no head before its camera is
// observed. When first person comes on it moves its camera for a quarter of a second, and drops a head it was given
// meanwhile, after which the session thinks a menu is open and waits two seconds. It draws no pair before it was sampled
// and asked to run.
struct Camera {
    static constexpr std::uint64_t kBlendMs = 250;
    std::atomic<unsigned> observed = 0;               // 1: view start, 2: view build start
    std::atomic<std::uint64_t> first_person = 0;      // since when, or 0
    std::atomic<std::int32_t> head = 0;               // the lease it gave, or 0
    std::atomic<bool> sampled = false, running = false;
    std::atomic<bool> dynamic = false;
    std::atomic<unsigned> sample_id = 0;
    std::atomic<bool> stale_projection = false, untracked = false;
    std::atomic<bool> delayed_sample = false, pending = false, building = false;
    std::atomic<unsigned> room_samples = 0, room_releases = 0;
    std::atomic<RoomTrial> trial = RoomTrial::Off;
    std::atomic<std::int64_t> trial_tick = 0;
    std::atomic<unsigned> trial_requests = 0, last_refused = 0, builder_refusals = 0;
    std::atomic<unsigned> renewals = 0, reports = 0;
    std::atomic<bool> cold = false;
    std::atomic<unsigned> retries = 0;
    std::atomic<bool> scene = false, rejected = false;  // a scene can draw a pair without a first-person head
    std::atomic<unsigned> scene_runs = 0, scene_stops = 0;
    std::atomic<bool> window = false, unavailable = false, queued_halves = false, stale_route = false;
    std::atomic<unsigned> scene_refusals = 0, route_refusals = 0, route_resamples = 0;
    std::atomic<bool> lost = false;                   // the game took it back by itself, and not for the menu button
    std::atomic<bool> silent = false;                 // no frame of the game comes to answer for it
} g_camera;

std::uint64_t IdOf(std::string_view text) {
    std::uint64_t id = 0;
    std::from_chars(text.data(), text.data() + text.size(), id);
    return id;
}

// head|arms begin, sample and end: the leases the session takes for the head and the hands.
std::optional<std::string> Lease(std::string_view request, std::string_view name, std::string& last, std::uint64_t& count) {
    if (!request.starts_with(name) || request.substr(name.size(), 1) != " ") return {};
    const auto rest = request.substr(name.size() + 1);
    const bool head = name == "head";
    if (rest.starts_with("begin ")) {
        if (head && g_camera.observed != 3) return Refuse("the camera is not observed");
        const auto id = ++g_leases;
        if (head) g_camera.head = id;
        return core::Json().Add("ok", true).Add("id", id).Text();
    }
    if (head && rest.starts_with("sample ")) {
        const auto since = g_camera.first_person.load();
        if (!since || GetTickCount64() - since < Camera::kBlendMs || IdOf(rest.substr(7)) != static_cast<std::uint64_t>(g_camera.head)) {
            g_camera.head = 0;  // the game drops it a frame after it took it
            return core::Json().Add("ok", false).Add("expired", true).Text();
        }
    }
    const std::lock_guard lock(g_heard.lock);
    if (rest.starts_with("sample ")) {
        last = rest.substr(7);
        ++count;
        if (head) {
            const auto [serial, rotation] = SerialOf(last);
            g_heard.rotations[serial] = rotation;
            if (g_heard.rotations.size() > 64) g_heard.rotations.erase(g_heard.rotations.begin());
        }
    } else if (rest.starts_with("end ")) {
        ++g_heard.ends;
        if (head) g_camera.head = 0;
    }
    return Ok();
}

// The game's own commands for the session, as far as it uses them. Empty for the host's.
std::optional<std::string> Game(const std::string& request) {
    if (request == "view start" || request == "view build start") {
        g_camera.observed |= request == "view start" ? 1 : 2;
        return Ok();
    }
    if (request == "viewpoint on") {
        auto none = std::uint64_t{0};
        g_camera.first_person.compare_exchange_strong(none, GetTickCount64());
        return Ok();
    }
    if (request == "viewpoint off") {
        if (ds2::RoomShown() && g_camera.first_person) {
            ++g_camera.room_releases;
            g_camera.untracked = false;
            g_camera.delayed_sample = false;
            if (g_camera.trial.exchange(RoomTrial::Off) != RoomTrial::Off)
                g_camera.pending = g_camera.building = g_camera.sampled = false;
        }
        g_camera.first_person = 0;
        g_camera.running = false;  // ends the first-person pair
        return Ok();
    }
    if (request == "viewpoint status" && g_camera.silent) {
        Sleep(750);  // what the host waits for a frame, and what it answers without one (Viewpoint::Request)
        return core::Json().Add("ok", false).Add("owned", false).Add("lost", false).Add("why", "no frame of the game came in time").Text();
    }
    if (request == "viewpoint status") return core::Json().Add("ok", true).Add("owned", g_camera.first_person != 0).Add("lost", g_camera.lost.load()).Text();
    if (request == "view pair sample") {
        if (g_camera.observed != 3) return Refuse("no matching single-view route");
        const auto trial = g_camera.trial.load();
        if (trial != RoomTrial::Off) {
            ++g_camera.trial_requests;
            if (trial == RoomTrial::Missing || trial == RoomTrial::Stale) return Refuse("no matching single-view route");
            if (g_camera.pending || g_camera.building) return Refuse("pair already requested");
        }
        if (g_camera.building.exchange(false)) return Refuse("pair already requested");
        if (g_camera.delayed_sample) g_camera.pending = true;
        if (ds2::RoomShown()) {
            ++g_camera.room_samples;
            g_camera.stale_projection = false;
        }
        if (g_camera.stale_route && g_camera.first_person && g_camera.route_refusals) {
            ++g_camera.route_resamples;
            g_camera.stale_route = false;
        }
        ++g_camera.sample_id;
        g_camera.sampled = true;
        if (trial != RoomTrial::Off) {
            g_camera.pending = true;
            return core::Json().Add("ok", true).Add("state", "pending").Add("sample", g_camera.sample_id.load()).Text();
        }
        return Ok();
    }
    if (request == "view pair keep") {
        const bool active = g_camera.running.load();
        if (active) ++g_camera.renewals;
        if (active && g_camera.cold) return R"({"ok": true, "requested": true, "cold_run": "37"})";
        return core::Json().Add("ok", active).Add("why", active ? "" : "no run to keep").Add("requested", active).Text();
    }
    if (request == "view pair retry 37" && g_camera.running && g_camera.cold) {
        ++g_camera.retries;
        g_camera.running = g_camera.sampled = g_camera.cold = false;
        g_showing = ds2::Drawn::Pair;  // still flat until the next successful sample and run
        return Ok();
    }
    if (request == "view pair scene kept") {
        if (!g_camera.scene || !g_camera.sampled || g_camera.first_person) return Refuse("no scene camera");
        if (g_camera.unavailable) {
            ++g_camera.scene_refusals;
            return Refuse("no matching single-view route");
        }
        ++g_camera.scene_runs;
        g_camera.running = true;
        return core::Json().Add("ok", true).Add("requested", true).Text();
    }
    if (request.starts_with("view pair run")) {
        if (g_camera.delayed_sample) return Refuse("the sampled route changed");
        if (g_camera.stale_projection) return Refuse("full-scale stereo needs the whole picture of the game");
        if (g_camera.untracked) return Refuse("waiting for the camera to take a tracked head");
        if (!g_camera.sampled) return Refuse("no valid sample for the original renderer profile");
        if (g_camera.dynamic) {
            return core::Json().Add("ok", false).Add("why", "no valid sample for the original renderer profile")
                .Add("stereo_block", "dynamic").Add("sample", g_camera.sample_id.load()).Add("state", "ready")
                .Add("requested", false).Add("restoring", false).Text();
        }
        if (g_camera.stale_route) {
            ++g_camera.route_refusals;
            return Refuse("the sampled route changed");
        }
        g_camera.running = true;
        return Ok();
    }
    if (request == "view pair off") {
        if (g_camera.scene) ++g_camera.scene_stops;
        g_camera.running = false;
        return Ok();
    }
    if (request == "view pair") {
        if (const auto trial = g_camera.trial.load(); trial != RoomTrial::Off) {
            const auto sample = g_camera.sampled ? g_camera.sample_id.load() : 0u;
            std::string_view state = "builder refused";
            if (!sample) state = trial == RoomTrial::Missing ? "builder refused" : "idle";
            else if (g_camera.pending.exchange(false)) g_camera.building = true, state = "pending";
            else if (trial == RoomTrial::Expired) g_camera.building = false, state = "expired";
            else if (g_camera.building.exchange(false)) g_camera.trial_tick = Qpc(), state = "building";
            else if (trial == RoomTrial::Builder && g_camera.last_refused.exchange(sample) != sample) ++g_camera.builder_refusals;
            core::Json report;
            if (trial == RoomTrial::Builder && state == "builder refused") report.Add("retry_builder", true);
            return report.Add("ok", true).Add("state", state).Add("sample", sample).Add("qpc_ticks", g_camera.trial_tick.load())
                .Raw("renderer", core::Json().Add("aa", 0).Add("dynamic", trial == RoomTrial::Incompatible)
                     .Add("scale", 1).Raw("modes", "[0, 3]").Text())
                .Add("requested", false).Add("restoring", false).Text();
        }
        if (g_camera.pending.exchange(false)) {
            g_camera.building = true;
            return core::Json().Add("ok", true).Add("state", "pending").Text();
        }
        g_camera.building = false;
        if (g_camera.running) ++g_camera.reports;
        return core::Json().Add("ok", true).Add("why", "").Add("state", g_camera.sampled ? "ready" : "idle")
            .Add("ended", g_camera.rejected ? "pair #" + std::to_string(g_camera.scene_runs.load()) + " the native eye builders rejected the pair" : "")
            .Add("requested", g_camera.running.load()).Add("restoring", false).Text();
    }
    if (auto answer = Lease(request, "head", g_heard.head, g_heard.heads)) return answer;
    return Lease(request, "arms", g_heard.arms, g_heard.hands);
}

std::string Ask(const std::string& request) {
    if (auto answer = Game(request)) return *answer;
    thread_local std::string answer(65536, '\0');
    answer[0] = '\0';
    g_host->ask(request.c_str(), answer.data(), answer.size());
    if (request.starts_with("pad xr sample ")) {
        const std::lock_guard lock(g_heard.lock);
        g_heard.pad = request.substr(14);
        ++g_heard.pads;
    }
    return answer.c_str();
}

bool Exploring() {
    if (g_fault) *g_nowhere = 1;
    return !g_in_menu;
}

void Lens(const std::optional<ds2::EyeLens>& lens) {
    if (const HANDLE witness = g_exit_witness.load(); !lens && g_process_exit && witness) SetEvent(witness);
    const std::lock_guard lock(g_heard.lock);
    g_heard.lens = lens;
    ++g_heard.lenses;
}

void OnFrame(live::Original<void(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource*)>& original, ID3D12Device* device,
             ID3D12CommandQueue* queue, ID3D12Resource* screen) {
    core::PictureHead head;
    {
        const std::lock_guard lock(g_heard.lock);
        const auto lease = static_cast<std::uint64_t>(g_camera.head.load());
        if (g_camera.running && lease && IdOf(g_heard.head) == lease) {
            head = core::PictureHead(SerialOf(g_heard.head).first);
            head.pose_lease = lease;
        }
    }
    g_frames.Drew(head, Qpc());
    original(device, queue, screen);
    g_host->frame();
    ds2::WantGamepad(g_vr && g_vr->session().on());
    g_update_devices(0);
}

// How long the game's thread waits for the mod to take a picture.
void OnPresented(live::Original<void(const live::Presented*)>& original, const live::Presented* picture) {
    original(picture);
    if (!g_vr || !picture || g_held || ++g_presented % g_every) return;
    LARGE_INTEGER start{}, end{}, rate{};
    g_shows = GetCurrentThreadId();
    g_card = picture->device;
    g_draw = g_guides.Give(*picture);
    auto shown = *picture;
    if (g_chart.page != fixture::SceneChart::Off) {
        if (ds2::SceneReading() != ds2::FullScene::No) g_camera.running = false;
        if (!g_chart.Present(shown, !g_camera.running)) return;
    }
    QueryPerformanceCounter(&start);
    g_vr->session().Show(shown);
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&rate);
    const auto us = static_cast<std::uint64_t>((end.QuadPart - start.QuadPart) * 1000000 / rate.QuadPart);
    for (auto longest = g_longest_us.load(); us > longest && !g_longest_us.compare_exchange_weak(longest, us);) {
    }
    ++g_shown;
    g_show_us += us;
}

bool Start(const live::Host& host, char* why, std::size_t size) {
    g_host = &host;
#ifdef VR_EYES_REFUSES
    std::snprintf(why, size, "it does not want to");
    return false;
#else
    const auto frame = GetProcAddress(GetModuleHandleW(nullptr), fakegame::kFrame);
    void* shown = host.place(live::kPresented);
    if (!frame || !shown || !live::Hook<OnFrame>::Set(host, reinterpret_cast<void*>(frame)) ||
        !live::Hook<OnPresented>::Set(host, shown)) {
        std::snprintf(why, size, "this is not the stand-in game with a host that shows its pictures");
        return false;
    }
    g_vr.Start(host, ds2::VrPorts{
        .ask = Ask,
        .exploring = Exploring,
        .exiting = [] { return g_quit.load(); },
        .showing = [](std::uint64_t) {
            return g_showing == ds2::Drawn::Pair && !g_camera.running && !g_camera.queued_halves ? ds2::Drawn::Flat : g_showing.load();
        },
        .scene = [] {
            if (!g_camera.scene || ds2::SceneReading() != ds2::FullScene::No) return ds2::SceneWay::Flat;
            return g_camera.window ? ds2::SceneWay::Window : ds2::SceneWay::Around;
        },
        .on_screen = [] { return g_camera.window.load(); },
        .drawn_head = [](std::int64_t qpc) {
            auto head = g_frames.Match(qpc);
            if (g_draw) head.draw_id = g_draw, head.draw_qpc = qpc;
            const std::lock_guard lock(g_heard.lock);
            g_heard.shown_head = head.serial;
            return head;
        },
        .lens = Lens,
        .guard = [](void (*body)(void*), void* context) { return g_host->guard(body, context); },
        .separation = [] { return 1.0; },
        .motors = [](std::uint64_t) { return g_devices.muted ? core::Motors{} : g_motors.load(); },
        .felt = [](core::FireInput) {
            const int done = g_cargo.exchange(0);
            return std::array{core::Tick{}, done == 1 ? core::kTaken : done == 2 ? core::kStowed : core::Tick{}};
        },
        .log = [](const std::string& line) { g_host->log(line.c_str()); }});
    ds2::FollowDevices(host, MakeDevices());
    return true;
#endif
}

void Stop() {
    g_vr.Stop();
    g_chart.Close();
    g_guides.Release();
    for (auto* call : {&g_no_queue, &g_no_list, &g_no_shader}) call->Forget();
    if (const HANDLE witness = g_exit_witness.exchange(nullptr)) CloseHandle(witness);
    if (g_layer) FreeLibrary(g_layer);
    g_layer = nullptr;
    ds2::StopDevices();
}

std::string Heard() {
    const std::lock_guard lock(g_heard.lock);
    core::Json out;
    out.Add("ok", true).Add("head", g_heard.head).Add("heads", g_heard.heads).Add("arms", g_heard.arms)
        .Add("hands", g_heard.hands).Add("pad", g_heard.pad).Add("pads", g_heard.pads).Add("lenses", g_heard.lenses)
        .Add("first_person", g_camera.first_person != 0).Add("leases_ended", g_heard.ends).Add("shown", g_shown.load()).Add("longest_us", g_longest_us.load())
        .Add("pair_renewals", g_camera.renewals.load()).Add("pair_reports", g_camera.reports.load())
        .Add("pair_retries", g_camera.retries.load()).Add("sample_id", g_camera.sample_id.load())
        .Add("scene_runs", g_camera.scene_runs.load()).Add("scene_stops", g_camera.scene_stops.load())
        .Add("scene_refusals", g_camera.scene_refusals.load()).Add("route_refusals", g_camera.route_refusals.load())
        .Add("route_resamples", g_camera.route_resamples.load())
        .Add("room_samples", g_camera.room_samples.load()).Add("room_releases", g_camera.room_releases.load())
        .Add("trial_requests", g_camera.trial_requests.load()).Add("builder_refusals", g_camera.builder_refusals.load())
        .Add("shown_head", g_heard.shown_head).Add("show_us", g_show_us.load());
    if (const auto drawn = g_heard.rotations.find(g_heard.shown_head); drawn != g_heard.rotations.end()) out.Add("shown_rotation", drawn->second);
    if (g_heard.lens) {
        const auto& [fields, separation, from, own, own_near] = *g_heard.lens;
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto& f = fields[eye];
            out.Add(eye ? "right_tangents" : "left_tangents",
                    std::to_string(f.left) + " " + std::to_string(f.right) + " " + std::to_string(f.down) + " " + std::to_string(f.up));
        }
        out.Add("separation_mm", separation * 1000);
    }
    return out.Text();
}

bool Command(const char* request, char* answer, std::size_t size) {
    if (ds2::TimeCommand(request, answer, size)) return true;
    const std::string_view text(request);
    std::string reply;
    if (text == "vr" || text.starts_with("vr ")) {
        reply = g_vr->Command(text);
    } else if (text == "panel" || text.starts_with("panel ")) {
        reply = g_vr->session().PanelCommand(text);
    } else if (text == "worker calls") {
        static thread_local unsigned calls = 0;
        reply = core::Json().Add("count", ++calls).Text();
    } else if (text == "heard") {
        reply = Heard();
    } else if (text == "chart window" || text == "chart around") {
        if (g_vr->session().on() || g_chart.page != fixture::SceneChart::Off) reply = Refuse("open the scene chart once before VR");
        else {
            g_camera.window = text == "chart window";
            g_camera.scene = g_in_menu = true;
            g_chart.Open(*g_host, g_camera.window ? ds2::SceneWay::Window : ds2::SceneWay::Around);
            reply = Ok();
        }
    } else if ((text == "chart film" || text == "chart menu") && g_chart.page != fixture::SceneChart::Off) {
        g_chart.page = text == "chart film" ? fixture::SceneChart::Film : fixture::SceneChart::Menu;
        g_camera.scene = g_camera.running = false;
        ds2::SettleScene(ds2::SceneWay::Flat, text == "chart film" ? decima::SceneFront::Film : decima::SceneFront::Covered);
        reply = Ok();
    } else if (text == "chart pad" || text == "chart labels" || text == "chart hidden" || text == "chart blank") {
        if (g_chart.page == fixture::SceneChart::Off) reply = Refuse("no scene chart");
        else {
            using Chart = fixture::SceneChart;
            g_chart.page = text == "chart pad" ? Chart::Pad : text == "chart labels" ? Chart::Labels : text == "chart hidden" ? Chart::Hidden : Chart::Blank;
            reply = Ok();
        }
    } else if (text == "scene window refused" || text == "scene around") {
        g_camera.window = text == "scene window refused";
        g_camera.unavailable = g_camera.window.load();
        g_camera.scene = true;
        g_in_menu = true;
        reply = Ok();
    } else if (text == "scene window ready") {
        g_camera.unavailable = false;
        reply = Ok();
    } else if (text == "scene camera fails") {
        if (!g_camera.scene || !g_camera.running || !g_camera.scene_runs) reply = Refuse("no scene pair");
        else {
            g_camera.queued_halves = g_camera.window.load();  // earlier pairs still reaching Present
            g_camera.rejected = true;
            g_camera.running = false;
            reply = Ok();
        }
    } else if (text == "scene native screen") {
        g_camera.queued_halves = false;
        reply = Ok();
    } else if (text == "first cold") {
        g_camera.cold = true;
        g_showing = ds2::Drawn::Flat;
        reply = Ok();
    } else if (text == "diagnosis dynamic" || text == "diagnosis clear") {
        g_camera.dynamic = text == "diagnosis dynamic";
        reply = Ok();
    } else if (text == "leave world") {
        g_in_menu = true;
        g_camera.trial = RoomTrial::Off;
        ds2::PublishRoom({});
        g_showing = ds2::Drawn::Flat;
        reply = Ok();
    } else if (text == "room missing" || text == "room stale" || text == "room expired" || text == "room incompatible" || text == "room builder") {
        g_camera.trial_tick = text == "room stale" ? Qpc() : 0;
        g_camera.sampled = text == "room stale";
        g_camera.pending = g_camera.building = false;
        g_camera.trial = text == "room missing" ? RoomTrial::Missing : text == "room stale" ? RoomTrial::Stale :
                         text == "room expired" ? RoomTrial::Expired : text == "room incompatible" ? RoomTrial::Incompatible : RoomTrial::Builder;
        ds2::PublishRoom(0);
        g_showing = ds2::Drawn::Pair;
        g_in_menu = false;
        reply = Ok();
    } else if (text == "room projection" || text == "room head" || text == "room delayed" || text == "room clear") {
        g_camera.stale_projection = text == "room projection";
        g_camera.untracked = text == "room head";
        g_camera.delayed_sample = text == "room delayed";
        ds2::PublishRoom(0);
        g_showing = ds2::Drawn::Pair;
        g_in_menu = false;
        reply = Ok();
    } else if (text == "enter world" || text == "enter world changed") {
        if (g_chart.page.exchange(fixture::SceneChart::Off) != fixture::SceneChart::Off) ds2::SettleScene(ds2::SceneWay::Flat, decima::SceneFront::Covered);
        g_camera.stale_route = text == "enter world changed";
        g_camera.scene = false;
        g_camera.window = false;
        g_camera.rejected = false;
        g_in_menu = false;
        g_showing = ds2::Drawn::Pair;
        reply = Ok();
    } else if (text == "camera taken" || text == "camera for menu") {
        g_camera.lost = text == "camera taken";
        g_camera.first_person = 0;
        g_camera.running = false;
        reply = Ok();
    } else if (text == "camera silent" || text == "camera answers") {
        g_camera.silent = text == "camera silent";
        reply = Ok();
    } else if (text == "game exit confirmed") {
        g_quit = true;
        reply = Ok();
    } else if (text == "exit witness") {
        const auto name = fakegame::StateName(GetCurrentProcessId()) + L"-vr-detach";
        if (!g_exit_witness) g_exit_witness = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str());
        reply = core::Json().Add("ok", g_exit_witness.load() != nullptr).Text();
    } else if (text.starts_with("pictures every ")) {
        g_every = std::max(1, std::atoi(std::string(text.substr(15)).c_str()));
        reply = Ok();
    } else if (text == "pictures hold" || text == "pictures go") {
        g_held = text == "pictures hold";
        reply = Ok();
    } else if (text.starts_with("layer load ")) {  // before VR starts: the session asks for the layers once, when it opens
        if (!g_layer) g_layer = LoadLibraryA(std::string(text.substr(11)).c_str());
        reply = core::Json().Add("ok", g_layer != nullptr).Text();
    } else if (text == "layer free") {
        const bool freed = g_layer && FreeLibrary(g_layer);
        g_layer = nullptr;
        reply = core::Json().Add("ok", freed).Text();
    } else if (text == "motion on" || text == "motion off") {
        g_guides.on = text == "motion on";
        reply = Ok();
    } else if (text.starts_with("refuse ")) {
        reply = RefuseCall(text.substr(7));
    } else if (text == "longest reset") {
        g_longest_us = 0;
        reply = Ok();
    } else if (text == "motors both" || text == "motors right" || text == "motors off") {
        g_motors = text == "motors both" ? core::Motors{1, 1} : text == "motors right" ? core::Motors{0, 1} : core::Motors{};
        reply = Ok();
    } else if (text == "cargo taken" || text == "cargo stowed") {
        g_cargo = text == "cargo taken" ? 1 : 2;
        reply = Ok();
    } else if (text == "mouse") {
        g_devices.mouse = true;
        reply = Ok();
    } else if (text == "devices") {
        reply = core::Json().Add("ok", true).Add("last", static_cast<int>(Player(0).last)).Add("lock", static_cast<int>(Player(0).lock))
            .Add("muted", g_devices.muted.load()).Add("mouse", g_devices.mouse.load()).Text();
    } else if (text == "fault") {
        g_fault = true;  // the session's thread asks `Exploring` every tenth of a second
        reply = Ok();
    } else if (text.starts_with("showing ")) {
        const auto name = text.substr(8);
        const bool known = name == "pair" || name == "flat" || name == "changing";
        if (known) g_showing = name == "pair" ? ds2::Drawn::Pair : name == "flat" ? ds2::Drawn::Flat : ds2::Drawn::Changing;
        reply = core::Json().Add("ok", known).Text();
    } else {
        return false;
    }
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

constexpr live::Mod kMod{&Start, &Stop, &Command};

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_DETACH && reserved) g_process_exit = true;
    return TRUE;
}

extern "C" __declspec(dllexport) const live::Mod* ds2vr_mod(std::uint32_t contract) {
    return contract == kLiveContract ? &kMod : nullptr;
}
