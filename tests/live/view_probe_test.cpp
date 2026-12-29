#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

#include "loader/live/command.h"

namespace {

using namespace ds2vr;

void Check(bool ok, std::string_view message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
        std::exit(1);
    }
}

bool Has(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

int g_calls = 0;
int g_arguments[7]{};
const void* g_expected_source = nullptr;

__declspec(noinline) std::uint64_t Consume(void* rs, const void* source, void* a3, void* a4, void* a5, void* a6,
                                          void* a7, void* a8) {
    Check(rs == &g_arguments[0] && source == g_expected_source && a3 == &g_arguments[1] && a4 == &g_arguments[2] &&
              a5 == &g_arguments[3] && a6 == &g_arguments[4] && a7 == &g_arguments[5] && a8 == &g_arguments[6],
          "every argument reaches the native consumer unchanged");
    return 40U + static_cast<std::uint64_t>(++g_calls);
}

decltype(&Consume) volatile g_consume = &Consume;

void Draw(const void* source) {
    g_expected_source = source;
    const int before = g_calls;
    Check(g_consume(&g_arguments[0], source, &g_arguments[1], &g_arguments[2], &g_arguments[3], &g_arguments[4],
                    &g_arguments[5], &g_arguments[6]) == 41U + static_cast<std::uint64_t>(before),
          "the native result reaches the caller unchanged");
    Check(g_calls == before + 1, "every call runs the native consumer once");
}

int g_builds = 0, g_productions = 0;
bool g_replace_camera = false;

__declspec(noinline) bool BuildCamera(void* output, const void* frustum) {
    const auto count = std::int32_t{6};
    auto* state = static_cast<std::byte*>(output);
    std::memcpy(state, frustum, 0x60);
    std::memcpy(state + 0xc0, &count, sizeof(count));
    // Match the native forward-Y perspective layout, including the inverse projection.
    const std::array<float, 16> projection{2,0,0,0, 0,1,0,1, 0,0,2,0, 0,-0.5f,0,0};
    const std::array<float, 16> inverse{0.5f,0,0,0, 0,0,0,-2, 0,0,0.5f,0, 0,1,0,2};
    std::memcpy(state + 0x110, projection.data(), sizeof projection);
    std::memcpy(state + 0x150, inverse.data(), sizeof inverse);
    const float component = 1;
    for (int i = 0; i < count; ++i) std::memcpy(state + 0x60 + i * 16, &component, sizeof(component));
    ++g_builds;
    return true;
}

decltype(&BuildCamera) volatile g_build = &BuildCamera;

int g_eye_records = 0;
void MakeEyeRecord(void* record, const void* state, const void* rect) {
    auto* bytes = static_cast<std::byte*>(record);
    std::memcpy(bytes + 0x20, state, 0x1e0);
    std::memcpy(bytes + 0x200, rect, 16);
    ++g_eye_records;
}

__declspec(noinline) void ProduceView(void* owner, const void* frustum, std::int32_t index, void* output, void* context) {
    Check(owner == &g_arguments[0] && index == 0 && output && context == &g_arguments[4],
          "the producer receives the original five arguments");
    std::array<std::byte, 0x1e0> state{};
    Check(g_build(state.data(), frustum), "the builder's success is passed to the producer");
    if (g_replace_camera) {
        const double replacement_x = 22;
        std::memcpy(state.data(), &replacement_x, sizeof(replacement_x));
    }
    auto* record = static_cast<std::byte*>(output);
    std::memcpy(record + 0x20, state.data(), state.size());
    const std::array<std::int32_t, 4> viewport{0, 0, 640, 480};
    std::memcpy(record + 0x200, viewport.data(), sizeof(viewport));
    ++g_productions;
}

decltype(&ProduceView) volatile g_produce = &ProduceView;

void Produce(const void* frustum, void* record) {
    const int before = g_builds, productions = g_productions;
    g_produce(&g_arguments[0], frustum, 0, record, &g_arguments[4]);
    Check(g_builds == before + 1 && g_productions == productions + 1, "builder and producer run exactly once");
}

template <std::size_t N>
void Put(std::array<std::byte, N>& bytes, std::size_t offset, const auto& value) {
    Check(offset <= N && sizeof(value) <= N - offset, "the fixture owns the field");
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 3 && LoadLibraryW(argv[1]), "the stand-in Steam DLL loads");
    const auto folder = std::filesystem::current_path() / ("view-probe-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    const auto dll = folder / "mod.dll";
    std::filesystem::copy_file(argv[2], dll, std::filesystem::copy_options::overwrite_existing);
    Log log;
    Check(log.Open(folder.wstring()), "the log opens");
    auto& host = *new Host(log, folder.wstring(), {{"SourceSetConsumer", reinterpret_cast<void*>(&Consume)},
                                                {"CameraStateSetFromFrustum", reinterpret_cast<void*>(&BuildCamera)},
                                                {"RecordFromCamera", reinterpret_cast<void*>(&MakeEyeRecord)},
                                                {"ViewRecordProducer", reinterpret_cast<void*>(&ProduceView)},
                                                {"DSCameraService SetEnableForceSubjectiveCameraMode, implementation", &g_arguments[0]},
                                                {"DSCameraService IsForceSubjectiveCamera, implementation", &g_arguments[0]},
                                                {"DSUISplashScreenMenuFunction title UI load", &g_arguments[0]},
                                                {"DSUIRootMenuController update", &g_arguments[0]}}, {});
    Reloader reloader(host, dll);
    Live live{host, reloader};
    const auto ask = [&](std::string_view request) { return Respond(live, std::string(request)); };
    std::string why;
    Check(reloader.Load(dll, why), why);
    const auto startup_hooks = host.Now().hooks;

    Check(Has(ask("head"), "\"active\": false"), "the head experiment is idle on reload");
    Check(Has(ask("head retry 6 5000"), "\"ok\": false") && Has(ask("head retry 0 100"), "\"ok\": false") &&
          Has(ask("head"), "\"active\": false"), "no previous verified board camera means no expedited lease");
    Check(Has(ask("head sample 9 100 1 0 0 0 1"), "\"expired\": true"),
          "a sender from another lease cannot change the camera");
    Check(Has(ask("head end 9"), "\"ok\": true"), "ending a lease that is already gone is harmless");
    Check(Has(ask("head pulse 5 0 0 0 0 0 1000"), "\"ok\": false") && host.Now().hooks == startup_hooks,
          "a pulse without matching native observations is refused without installing hooks");

    Check(Has(ask("path"), "\"recording\": false, \"count\": 0, \"frames\": []") && Has(ask("path start"), "\"ok\": true") &&
              Has(ask("path 12"), "\"recording\": true") && Has(ask("path stop"), "\"ok\": true") &&
              Has(ask("path 1x"), "\"ok\": false") && host.Now().hooks == startup_hooks,
          "the frames of a walk are recorded only between start and stop");
    Check(Has(ask("help"), "\"view\":"), "the development command appears in help");
    Check(Has(ask("stereo"), "SourceSetConsumer"), "an unmodified probe fixture has no DS2 stereo signature");

    std::array<std::byte, 0x18> set{};
    std::array<std::byte, 0xA60> record{};
    Put(set, 0, std::int32_t{1});
    Put(set, 4, std::int32_t{1});
    Put(set, 8, record.data());
    Put(set, 16, std::int32_t{9});
    Put(record, 0x20, std::array{1.375, 2345678.123456, -3.25});
    Put(record, 0x38, std::array{0.f, 1.f, 0.f, -1.f, 0.f, 0.f, 0.f, 0.f, 1.f});
    Put(record, 0x60, std::array{0.125f, 200.f, 0.1f, -0.125f, -0.25f, 0.3125f});
    Put(record, 0x200, std::array<std::int32_t, 4>{10, 20, 1920, 1080});
    Put(record, 0x898, std::int32_t{9});
    Put(record, 0x89C, std::int32_t{2});
    const auto original_set = set;
    const auto original_record = record;

    Draw(set.data());
    Check(Has(ask("view"), "\"armed\": false") && host.Now().hooks == startup_hooks,
          "an unarmed observation performs no reads and installs no hook");
    Check(Has(ask("view invalid"), "\"ok\": false") && host.Now().hooks == startup_hooks,
          "an invalid command cannot arm the probe");
    Check(Has(ask("view start"), "\"armed\": true") && host.Now().hooks == startup_hooks + 1,
          "explicit start installs the managed hook");
    const std::string stereo = ask("stereo");
    Check(Has(stereo, "\"ok\": false") && !Has(stereo, "SourceSetConsumer") && Has(stereo, "RecordFromCamera"),
          "stereo knows the host owns the view hook and still checks the other signatures");
    Draw(set.data());
    const std::string first = ask("view");
    Check(Has(first, "\"planes\": [") && Has(first, "\"camera_to_projected\": [") &&
              Has(first, "\"world_to_projected\": ["), "report the consumer's camera for comparison with its producer");
    Check(Has(first, "\"calls\": 1") && Has(first, "\"view_count\": 1") && Has(first, "\"set_flags\": 9"),
          "capture the single native view set");
    Check(Has(first, "\"index\": 2") && Has(first, "\"viewport\": [10,20,1920,1080]"),
          "a single view exposes the native index and viewport");
    Check(Has(first, "\"position\": [1.375,2345678.123456,-3.25]") && Has(first, "\"right\": [0,1,0]") &&
              Has(first, "\"forward\": [-1,0,0]") && Has(first, "\"up\": [0,0,1]"),
          "the native world basis is right, forward, up with vertical Z");
    Check(Has(first, "\"near\": 0.125") && Has(first, "\"bottom\": -0.125") && Has(first, "\"left\": -0.25") &&
              Has(first, "\"right\": 0.3125") && Has(first, "\"projection_mode\": 0"),
          "capture the asymmetric frustum");
    Check(set == original_set && record == original_record, "observation does not change the supplied data");

    Put(set, 0, std::int32_t{2});
    Put(set, 8, static_cast<void*>(nullptr));
    Draw(set.data());
    const std::string multiple = ask("view");
    Check(Has(multiple, "\"multiple_views\": 1") && Has(multiple, "\"view_count\": 2") &&
              Has(multiple, "\"record\": null"),
          "report native multiview without selecting a camera");
    void* unreadable = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    Check(unreadable != nullptr, "the protected fixture page exists");
    Put(set, 0, std::int32_t{1});
    Put(set, 8, unreadable);
    Draw(set.data());
    Draw(unreadable);
    VirtualFree(unreadable, 0, MEM_RELEASE);
    const std::string refused = ask("view");
    Check(Has(refused, "\"read_failures\": 2") && Has(refused, "\"view_count\": null"),
          "an unreadable record or set does not fault or block the native call");

    Check(Has(ask("view stop"), "\"armed\": false"), "explicit stop disarms the probe");
    Draw(original_set.data());
    Check(Has(ask("view"), "\"calls\": 4"), "stopping freezes the reported samples");
    Check(Has(ask("view start"), "\"calls\": 0"), "each new observation starts with no old samples");
    Draw(original_set.data());
    Check(reloader.Load(dll, why) && host.Now().version == 2, why);
    Draw(original_set.data());
    const std::string next = ask("view");
    Check(Has(next, "\"armed\": false") && Has(next, "\"calls\": 0") && Has(next, "\"last\": null"),
          "a real DLL swap drops the old observation");
    Check(Has(ask("view start"), "\"armed\": true") && host.Now().hooks == startup_hooks + 1,
          "a replacement reuses the same host-managed view route");
    Draw(original_set.data());
    Check(Has(ask("view"), "\"calls\": 1"), "the replacement can observe a new view");
    const auto before_build = host.Now().hooks;
    Check(Has(ask("view build"), "\"armed\": false") && host.Now().hooks == before_build,
          "the camera build observation starts idle");
    Check(Has(ask("view build start"), "\"armed\": true") && host.Now().hooks == before_build + 2,
          "the build observation adds only the producer and builder routes");
    std::array<std::byte, 0x1e0> outside{};
    Check(g_build(outside.data(), original_record.data() + 0x20), "the native builder runs outside the producer");
    Check(Has(ask("view build"), "\"producers\": 0"), "a different builder caller does not become the gameplay view");
    Produce(original_record.data() + 0x20, record.data());
    const auto built = ask("view build");
    Check(Has(built, "\"producers\": 1") && Has(built, "\"builder_calls\": 1") && Has(built, "\"matches_output\": true"),
          "the builder output is associated with the containing view production");
    Check(Has(built, "\"plane_count\": 6") && Has(built, "\"viewport\": [0,0,640,480]"),
          "read the native culling plane count and the completed viewport");
    g_replace_camera = true;
    Produce(original_record.data() + 0x20, record.data());
    const auto changed = ask("view build");
    Check(Has(changed, "\"matches_output\": false") && Has(changed, "\"matched\": 1") &&
              Has(changed, "\"replaced\": 1") && Has(changed, "\"unpaired\": 0"),
          "detect and count replacement of the built camera inside production");
    g_replace_camera = false;
    Check(Has(ask("view build stop"), "\"armed\": false"), "the build observation can be stopped");
    Produce(original_record.data() + 0x20, record.data());
    Check(Has(ask("view build"), "\"producers\": 2"), "the stopped observation retains its results");

    Check(Has(ask("view pair"), "\"state\": \"idle\"") && Has(ask("view pair sample"), "\"ok\": false"),
          "no pair without a current production and consumer");
    Check(Has(ask("view build start"), "\"armed\": true"), "enable camera correlation for the eye pair");
    auto single = original_set;
    Put(single, 16, std::int32_t{1});
    Put(record, 0x898, std::int32_t{1});
    Put(record, 0x89C, std::int32_t{0});
    Produce(original_record.data() + 0x20, record.data());
    Draw(single.data());
    const auto unchanged = record;
    Check(Has(ask("view pair sample"), "\"state\": \"pending\""), "queue a single local pair");
    Check(Has(ask("view pair sample"), "\"ok\": false"), "a queued request cannot be overwritten");
    Produce(original_record.data() + 0x20, record.data());
    Draw(single.data());
    std::string keep;
    Check(host.Ask("view pair keep", keep) && Has(keep, "\"ok\": false") && Has(keep, "no run to keep") &&
              Has(keep, "\"requested\": false") && !Has(keep, "\"camera\"") && !Has(keep, "\"renderer\""),
          "a heartbeat cannot start a pair and carries no camera or renderer report");
    const auto pair = ask("view pair");
    Check(Has(pair, "\"ended\": \"") && Has(pair, "\"wide_lens\": {\"samples_kept\": 0"), "the pair reports why it ended and the zooms it held");
    Check(g_eye_records == 2 && record == unchanged && Has(pair, "\"state\": \"ready\"") &&
              Has(pair, "\"viewport\": [0,0,320,480]") && Has(pair, "\"viewport\": [0,0,640,480]"),
          "construct the two local eyes, the right one over the whole target, and forward only the untouched source");
    Check(Has(pair, "\"left\": -0.140625") && Has(pair, "\"right\": 0.140625") && Has(pair, "\"bottom\": -0.125"),
          "fit the pair's horizontal frusta to the split while keeping vertical FOV");
    Draw(single.data());
    Check(g_eye_records == 2, "no repeated submissions");
    std::string refused_pulse;
    Check(Has(ask("view pair pulse"), "the host cannot confirm a stereo frame") &&
          Has(ask("view pair off"), "\"ok\": true"), "the command pipe exposes a gated trial and release");
    Check(host.Ask("view pair pulse", refused_pulse) && Has(refused_pulse, "the host cannot confirm a stereo frame") &&
          Has(refused_pulse, "\"submitted_pairs\": 0"), "a ready sample cannot publish without the host gate");
    // Asked of the mod itself: the pipe's own word "view" knows nothing of a scene.
    std::string scene, no_length;
    Check(host.Ask("view pair scene 1000 2", scene) && Has(scene, "the host cannot confirm a stereo frame") && Has(scene, "\"submitted_pairs\": 0") &&
              host.Ask("view pair scene x", no_length) && Has(no_length, "METRES to the subject"), "nor can one from the camera that the game holds");
    Check(Has(ask("scene pair x"), "scene pair MS") && Has(ask("scene"), "\"pair\": \"off\""), "and nothing of a scene has begun");
    Check(Has(ask("view pair sample"), "\"state\": \"pending\""), "queue a new request");
    ask("view build stop");
    Draw(single.data());
    Check(g_eye_records == 2 && Has(ask("view pair"), "\"state\": \"idle\""), "stop cancels pending sampling");

    Check(reloader.Load(dll, why) && host.Now().version == 3, why);
    Check(Has(ask("view build"), "\"armed\": false") && Has(ask("view build"), "\"producers\": 0"),
          "a replacement starts with no camera production data");
    Check(Has(ask("view build start"), "\"armed\": true") && host.Now().hooks == before_build + 2,
          "the replacement retains the two host routes without reinstalling");
    Produce(original_record.data() + 0x20, record.data());
    Check(Has(ask("view build"), "\"matches_output\": true"), "the replacement can observe another production");
    // The zoom of an interaction settles after the player's own view is back. The game still shows a picture that it built
    // before the head was taken, and the lens of that one is a little narrower.
    ask("view start");
    const auto show = [&](float zoom, bool shown = true) {
        auto frustum = original_record;
        for (std::size_t edge = 0; edge < 4; ++edge)
            Put(frustum, 0x68 + edge * 4, std::array{0.1f, -0.125f, -0.25f, 0.3125f}[edge] * zoom);
        Produce(frustum.data() + 0x20, record.data());
        if (shown) Draw(single.data());
    };
    for (int n = 0; n < 4; ++n) show(1);
    show(0.999917f, false);
    const auto taken = ask("head begin 1000");
    Check(Has(taken, "\"ok\": true") && Has(taken, "\"active\": true"), taken);
    Draw(single.data());
    const auto held = ask("head");
    Check(Has(held, "\"active\": true"), "a picture built before the head was taken does not take it away: " + held);
    ask("head off");
    Check(host.TurnOff(why), why);
    Draw(original_set.data());
}
