// A refused start never reaches OpenXR. It must give back the GPU pictures and wait for a new producer on restart.
#include "ds2/vr_session.h"

#include <chrono>
#include <thread>

#include "../render/region_bench.h"

int main() {
    using namespace bench;
    Gpu gpu;
    const auto frame = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 32, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                   D3D12_RESOURCE_STATE_PRESENT);
    ds2::VrPorts ports{};
    std::atomic<unsigned> attempts = 0;
    ports.ask = [&](const std::string& request) {
        if (request == "simulator") ++attempts;
        return std::string(R"({"ok": false, "why": "test refusal"})");
    };
    ports.guard = [](auto body, void* context) { body(context); return true; };
    ports.lens = [](const auto&) {};
    std::atomic<bool> block = false, entered = false;
    ports.showing = [&](auto) {
        if (block) {
            entered = true;
            while (block) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return ds2::Drawn::Pair;
    };
    ds2::VrSession session(std::move(ports));
    for (unsigned pass = 0; pass < 2; ++pass) {
        session.Start(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        Check(attempts == pass && session.running(), "a session starts with no picture from its predecessor");
        Check(session.Report().find("\"gpu_retries\": 0") != std::string::npos, "a fresh session starts with no graphics retries");
        for (const char* zero : {"\"screens_reused\": 0", "\"heads_no_camera\": 0", "\"heads_expired\": 0",
                                 "\"heads_no_serial\": 0", "\"heads_not_found\": 0", "\"ofxr_clock\": false",
                                 "\"ofxr_head_checks\": 0", "\"ofxr_heads\": 0", "\"ofxr_waits\": 0", "\"ofxr_pair_wakes\": 0"}) {
            Check(session.Report().find(zero) != std::string::npos, "session starts with empty matching and reuse counters");
        }
        session.Show({gpu.device.Get(), gpu.queue.Get(), frame.Get(), pass + 1, 1, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709});
        for (int i = 0; session.running() && i < 500; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        Check(attempts == pass + 1 && !session.running() && session.drew_pairs(), "one picture reached the refusal");
        Check(session.Stop(1000), "the refused session can be stopped");
        Check(session.Report().find("\"pictures\": 0") != std::string::npos, "the stopped session released its picture ring");
    }
    block = true;
    session.Start(false);
    std::jthread producer([&] { session.Show({gpu.device.Get(), gpu.queue.Get(), frame.Get(), 3, 1, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709}); });
    for (int i = 0; !entered && i < 1000; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Check(entered, "a presentation is stuck inside the producer");
    Check(session.Stop(500), "a stuck producer cannot trap the session thread in teardown");
    block = false;
    producer.join();
    session.Start(false);
    Check(session.running() && session.Report().find("\"pictures\": 0") != std::string::npos, "stale producer discarded before restart");
    Check(session.Stop(1000), "stop while waiting for the first picture");
}
