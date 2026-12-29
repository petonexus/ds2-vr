// A hidden D3D12 stand-in exercises the same factory and Present routes as the development probe.
#include "running_game.h"

#include <charconv>
#include <future>

using namespace livetest;

namespace {

std::uint64_t Number(const std::string& report, const std::string& key) {
    const std::string token = "\"" + key + "\": ";
    const auto start = report.find(token);
    std::uint64_t value = 0;
    if (start != std::string::npos) std::from_chars(report.data() + start + token.size(), report.data() + report.size(), value);
    return value;
}

std::uint64_t CheckStamped(const fs::path& file, UINT width, UINT height, std::uint64_t buffer_index) {
    const sim::Picture picture(file);
    Check(picture.width() == width && picture.height() == height, "the copy has the native backbuffer dimensions");
    const auto left = picture.at(width / 4, height / 2), right = picture.at(3 * width / 4, height / 2);
    const auto left_frame = static_cast<std::uint64_t>(left.blue) * 256 + left.green;
    const auto right_frame = static_cast<std::uint64_t>(right.red) * 256 + right.green;
    const auto index = left.red == 255 ? 0u : (left.red == 191 ? 1u : 2u);
    Check(index == buffer_index && index < 2 && right.blue == 255 && left_frame && left_frame == right_frame,
          "the two regions belong to one and the same presented frame");
    std::printf("frame %llu, buffer %llu, %u x %u, ID agrees in both regions\n",
                static_cast<unsigned long long>(left_frame), static_cast<unsigned long long>(buffer_index), width, height);
    return left_frame;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 3, "pass the stand-in and its mod");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const auto folder = sim::RunFolder();
    fs::create_directories(folder);
    RunningGame game(argv[1], folder, argv[2], L"--presentation-fixture");
    game.Until("the presentation window", [&] { return game.state().presentation_window.load() != 0; });
    const auto initial = game.Ask("present");
    Check(Has(initial, "\"ok\": true") && Number(initial, "factory_hooks"), "the development host has active factory observation");

    const auto hwnd = game.state().presentation_window.load();
    Check(hwnd != 0 && !IsWindowVisible(reinterpret_cast<HWND>(hwnd)), "the fixture never shows its window");
    game.state().presentation_begin = true;
    game.Until("the native presentation to be observed", [&] { return game.state().presentations >= 12; });
    const auto report = game.Ask("present");
    Check(Number(report, "hwnd") == hwnd && Number(report, "device") && Number(report, "queue") && Number(report, "chain"),
          "the hidden swapchain is linked to the actual device and direct queue");
    Check(Number(report, "present") && Number(report, "present1") && Number(report, "tests") &&
          Number(report, "last_qpc") && Number(report, "qpc_frequency"),
          "Present, Present1 and test calls are measured independently");
    Check(Number(report, "render_submits") && Number(report, "submit_qpc") && Number(report, "submit_tid"),
          "the associated render queue was observed submitting lists");
    Check(Number(report, "handoff_calls") > 0 && Has(report, "\"handoff_buffer_busy\"") &&
          Has(report, "\"handoff_get_buffer_failed\"") && Has(report, "\"handoff_source_busy\""),
          "count native handoff attempts and each contention site separately from report statistics");
    const auto id = std::to_string(Number(report, "id"));
    Check(Has(game.Ask("present copy 9999999"), "\"ok\": false"), "a chain never observed in this process is refused");
    const auto owner_folder = folder / "ds2vr";
    const auto copy = [&](const std::string& name) {
        const auto reply = game.Ask("present copy " + id + " " + name);
        Check(Has(reply, "\"ok\": true") && Number(reply, "texture") && Number(reply, "qpc") &&
              Number(reply, "chain_id") == std::stoull(id), "the presentation returned a fenced GPU copy: " + reply);
        return reply;
    };

    const auto before = game.state().presentations.load();
    const auto first_copy = copy("presentation-original");
    const auto first_frame = CheckStamped(owner_folder / "presentation-original_present.png", 1280, 720, Number(first_copy, "index"));
    Check(first_frame > before && first_frame <= game.state().frames.load(), "the stamp belongs to this live copy request");
    Check(Number(first_copy, "index") < 2, "the copied buffer index belongs to the selected chain");
    Check(Number(game.Ask("present"), "saved_copy") == Number(first_copy, "copy"), "the GPU copy remains resident for a later consumer");

    game.state().presentation_resize = 1;
    game.Until("the original DXGI resize", [&] { return Number(game.Ask("present"), "resizes") >= 1; });
    const auto resized_copy = copy("presentation-resized");
    const auto second_frame = CheckStamped(owner_folder / "presentation-resized_present.png", 640, 360, Number(resized_copy, "index"));
    Check(second_frame > first_frame && Number(resized_copy, "copy") > Number(first_copy, "copy"),
          "the resized chain captures a newer frame with fresh storage");

    game.state().presentation_pause = true;
    game.Until("the stand-in to pause its presentations", [&] { return game.state().presentation_paused.load(); });
    auto waiting = std::async(std::launch::async, [&] { return game.Ask("present copy " + id + " presentation-cancelled"); });
    game.Until("a pending capture", [&] { return Number(game.Ask("present"), "pending_copy") != 0; });
    Check(Has(game.Ask("present stop"), "\"ok\": true"), "the dev host cancels a pending copy before the next frame");
    Check(Has(waiting.get(), "\"ok\": false") && !fs::exists(owner_folder / "presentation-cancelled_present.png"),
          "cancelling a request produces no image");
    const auto stopped = game.Ask("present");
    Check(Number(stopped, "saved_copy") == 0 && Has(stopped, "\"measuring\": false"),
          "stop drops the published GPU texture and disarms observation");
    const auto stopped_at = game.state().presentations.load();
    game.state().presentation_pause = false;
    game.Until("the native calls to advance with observation disabled",
               [&] { return game.state().presentations > stopped_at + 5; });
    const auto without_hooks = game.Ask("present");
    Check(Number(stopped, "submitted") == Number(without_hooks, "submitted"), "the stopped probe records no later present");
    game.state().presentation_pause = true;
    game.Until("the stand-in to pause again", [&] { return game.state().presentation_paused.load(); });

    Check(Has(game.Ask("present start"), "\"ok\": true"), "the probe can be explicitly rearmed after rollback");
    const auto started = std::chrono::steady_clock::now();
    const auto timed_out = game.Ask("present copy " + id);
    const auto elapsed = RunningGame::Since(started);
    Check(Has(timed_out, "\"ok\": false") && elapsed >= 2.0 && elapsed < 5.0,
          "a fully stalled renderer cancels the request under a bounded wait");
    const auto paused_at = game.state().presentations.load();
    game.state().presentation_pause = false;
    game.Until("the unmodified presentation to resume", [&] { return game.state().presentations > paused_at + 5; });
    Check(Number(game.Ask("present"), "saved_copy") == 0, "no cancelled capture ran on a later frame");

    game.state().presentation_resize = 2;
    game.Until("the creation queue proof to be invalidated",
               [&] { return Has(game.Ask("present"), "\"queue_confirmed\": false"); });
    Check(Has(game.Ask("present copy " + id), "\"ok\": false"),
          "the original creation queue cannot authorize a copy after ResizeBuffers1 supplies queues");
    game.state().presentation_end = true;
    game.Until("the game to release its last swapchain", [&] { return game.state().presentation_ended.load(); });
    game.Until("the host to retire the dead chain before process exit", [&] {
        const auto after = game.Ask("present");
        return Has(after, "\"ok\": true") && Has(after, "\"chains\": []");
    }, 2.0);
    Check(game.Close() == 0, "the original app still closes normally");
    return 0;
}
