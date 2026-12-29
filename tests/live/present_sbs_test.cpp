// Read the two textures the OpenXR simulator actually composed, from a changing D3D12 stand-in backbuffer.
#include <dxgiformat.h>

#include <charconv>

#include "running_game.h"

using namespace livetest;

namespace {

std::uint64_t Number(const std::string& reply, std::string_view key) {
    const auto token = "\"" + std::string(key) + "\": ";
    const auto start = reply.find(token);
    std::uint64_t value = 0;
    if (start != std::string::npos) std::from_chars(reply.data() + start + token.size(), reply.data() + reply.size(), value);
    return value;
}

std::filesystem::path Shot(RunningGame& game, const fs::path& folder, const std::string& name, UINT width, UINT height) {
    const auto before = sim::StateNumber(folder, "cmdSeq");
    const auto temp = folder / "sbs-next.txt";
    std::ofstream(temp, std::ios::binary) << "capture size " << width << " " << height
        << "\ncapture tag " << name << "\ncapture next 1\n";
    static unsigned serial = 0;
    fs::last_write_time(temp, fs::file_time_type::clock::now() + std::chrono::seconds(++serial));
    fs::rename(temp, folder / "command.txt");
    game.Until("the simulator to receive the capture command", [&] { return sim::StateNumber(folder, "cmdSeq") > before; });
    Check(sim::ReadShared(folder / "state.json").find("\"lastCmdError\": \"\"") != std::string::npos,
          "the simulator accepted the optical capture");
    const auto pair = folder / "capture" / name;
    game.Until("the simulator to save both eye images", [&] {
        return sim::StateNumber(folder, "captureFiniteOutstanding") == 0 &&
               fs::exists(pair.wstring() + L"_left.png") && fs::exists(pair.wstring() + L"_right.png");
    });
    return pair;
}

bool Colour(sim::Pixel pixel, int red, int green, int blue) {
    return std::abs(pixel.red - red) <= 3 && std::abs(pixel.green - green) <= 3 && std::abs(pixel.blue - blue) <= 3;
}

std::uint64_t CheckEyes(const fs::path& pair, UINT width, UINT height) {
    const sim::Picture left(pair.wstring() + L"_left.png"), right(pair.wstring() + L"_right.png");
    Check(left.width() == width && right.width() == width && left.height() == height && right.height() == height,
          "both compositor images have the eye swapchain dimensions");
    const auto l = left.center(), r = right.center();
    const auto left_frame = static_cast<std::uint64_t>(l.blue) * 256 + l.green;
    const auto right_frame = static_cast<std::uint64_t>(r.red) * 256 + r.green;
    Check((l.red == 255 || l.red == 191) && r.blue == 255 && left_frame && left_frame == right_frame,
          "the compositor's left and right eyes carry the same native frame id in the right order");
    const auto lp = left.at(width / 2, height / 4), rp = right.at(width / 2, height / 4);
    Check(Colour(lp, 64, 121, 183) && Colour(rp, 193, 95, 37),
          "the SDR midtones survive SRV decoding, eye rendering and compositor output");
    const auto seam_l = left.at(width - 2, height / 2), seam_r = right.at(1, height / 2);
    Check(Colour(seam_l, l.red, l.green, l.blue) && Colour(seam_r, r.red, r.green, r.blue),
          "filtering at either end does not read any texel from the other eye");
    std::printf("OpenXR pair %llu at %u x %u; RGB preserved in both eyes\n",
                static_cast<unsigned long long>(left_frame), width, height);
    return left_frame;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Check(argc == 3, "pass the stand-in and its SBS mod");
    sim::Ok(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    const auto folder = sim::RunFolder();
    fs::create_directories(folder);
    RunningGame game(argv[1], folder, argv[2], L"--presentation-fixture --sbs-colors");
    game.Until("the presentation window and DXGI observer", [&] {
        return game.state().presentation_window.load() && Number(game.Ask("present"), "factory_hooks");
    });
    const auto hwnd = game.state().presentation_window.load();
    Check(hwnd && !IsWindowVisible(reinterpret_cast<HWND>(hwnd)), "the stand-in stays hidden");
    game.state().presentation_begin = true;
    game.Until("the SBS fixture mod", [&] { return Has(game.Ask("status"), "\"running\": true"); });

    const auto capture = [&](const std::string& name, UINT width, UINT height, DXGI_FORMAT format) {
        const auto lower = game.state().presentations.load();
        const auto request = game.Ask("sbs next");
        const auto id = Number(request, "requested");
        Check(Has(request, "\"ok\": true") && id, "request one copy of the live backbuffer");
        std::string report;
        game.Until("the copied presentation to reach OpenXR", [&] {
            report = game.Ask("sbs status");
            if (!Has(report, "\"ok\": true")) Fail("the fixture stopped submitting: " + report);
            return Number(report, "submitted") == id;
        });
        Check(Number(report, "width") == width && Number(report, "height") == height && Number(report, "format") == format,
              "the submitted source reports the actual swapchain format and extent: " + report);
        const auto eye_width = static_cast<UINT>(Number(report, "eye_width"));
        const auto eye_height = static_cast<UINT>(Number(report, "eye_height"));
        Check(eye_width && eye_height && (eye_width != width / 2 || eye_height != height),
              "the eye texture uses the OpenXR extent independently of the desktop");
        const auto frame = CheckEyes(Shot(game, folder, name, eye_width, eye_height), eye_width, eye_height);
        const auto& accepted = game.state().accepted_frames;
        Check(frame > lower && accepted[frame % accepted.size()] == frame,
              "the compositor received a fresh frame accepted by the original DXGI Present");
        return frame;
    };

    const auto first = capture("sbs-rgba", 1280, 720, DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto initial = game.Ask("present");
    Check(Has(initial, "\"color_space\": 0") && Has(initial, "\"color_source\": \"dxgi_default\""),
          "a native SDR creation reports the DXGI default with its provenance");
    game.state().presentation_resize = 3;  // fixture: resize the same HWND swapchain, changing format as well
    game.Until("stand-in resize", [&] { return Number(game.Ask("present"), "resizes") >= 1; });
    Check(Has(game.Ask("present"), "\"color_source\": \"unknown\""),
          "a resize expires the creation color default until it is observed again");
    const auto second = capture("sbs-bgra", 640, 360, DXGI_FORMAT_B8G8R8A8_UNORM);
    game.state().presentation_resize = 4;
    game.Until("stand-in R10 resize and explicit SDR", [&] {
        const auto report = game.Ask("present");
        return Number(report, "resizes") >= 2 && Has(report, "\"color_space\": 0") &&
               Has(report, "\"color_source\": \"set\"") && Number(report, "color_sets") >= 1;
    });
    const auto ten_bit = capture("sbs-r10-sdr", 3440, 1440, DXGI_FORMAT_R10G10B10A2_UNORM);
    Check(ten_bit > second && second > first, "all three captures use different native presentations");
    Check(sim::StateNumber(folder, "framesDiscarded") == 0, "the simulator did not discard an OpenXR frame");
    Check(Has(game.Ask("sbs close"), "\"ok\": true"), "request OpenXR teardown while the owner is still running");
    game.Until("the fixture to release OpenXR outside the loader lock",
               [&] { return Has(game.Ask("sbs status"), "\"closed\": true"); });
    const auto exit = game.Close();
    Check(exit == 0, "the stand-in closes normally after XR rendering, exit " + std::to_string(exit));
    return 0;
}
