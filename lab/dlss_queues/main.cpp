// Is DLSS on a compute queue the same picture, and does the pair get shorter when it runs beside the drawing? (#134)
//
//   dlss_queues --software                       a rehearsal without the graphics card, with a stand-in for DLSS
//   dlss_queues --card --dlss <folder>           on the real card, only in a time its owner gives: a second or two
//   dlss_queues --card --dlss <folder> --beside  and then beside heavy drawing, until --seconds are over
#include <windows.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

#include "stages.h"
#include "stand_in.h"
#ifdef DS2VR_WITH_DLSS
#include "ngx.h"
#endif

namespace {

using namespace queues;
using std::chrono::seconds;

constexpr int kMostSeconds = 60;

struct Options {
    bool software = false, card = false, beside = false;
    std::filesystem::path dlss;
    int seconds = 10;
    Wanted wanted;
    Shape shape{{1432, 1616, 1792, 2016}, 2864, 1616, 100000};  // an eye and the picture of both, as the mod has them at 80 % drawn
};

UINT Number(const std::string& text, UINT least, UINT most) {
    char* end = nullptr;
    const unsigned long value = std::strtoul(text.c_str(), &end, 10);
    if (text.empty() || *end || value < least || value > most) throw std::runtime_error(std::format("{} is not a number from {} to {}", text, least, most));
    return static_cast<UINT>(value);
}

Options Read(int count, char** words) {
    Options options;
    for (int i = 1; i < count; ++i) {
        const std::string_view word = words[i];
        const auto value = [&] {
            if (++i >= count) throw std::runtime_error(std::format("{} needs a value", word));
            return std::string(words[i]);
        };
        if (word == "--software") options.software = true;
        else if (word == "--card") options.card = true;
        else if (word == "--beside") options.beside = true;
        else if (word == "--dlss") options.dlss = value();
        else if (word == "--seconds") options.seconds = static_cast<int>(Number(value(), 1, kMostSeconds));
        else if (word == "--eyes") options.wanted.eyes = Number(value(), 1, Bench::kEyes);
        else if (word == "--drawing-ms") options.wanted.drawing_ms = Number(value(), 1, 30);
        else if (word == "--rounds") options.wanted.rounds = Number(value(), 1, 9);
        else throw std::runtime_error(std::format("{} is not known here", word));
    }
    if (options.software == options.card) throw std::runtime_error("say --software or --card");
    if (options.card && options.dlss.empty()) throw std::runtime_error("--card needs --dlss and the folder of nvngx_dlss.dll");
    options.wanted.beside = options.beside;
    if (options.software) {  // small and little: the processor does it all
        options.shape = {{179, 202, 224, 252}, 358, 202, 500};
        options.wanted.units = 2;
        options.wanted.frames = 8;
        options.wanted.rounds = 1;
    }
    return options;
}

// A game on this computer has the card to itself: the bench never runs beside one.
const char* Busy() {
    DWORD app = 0, size = sizeof app;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"RunningAppID", RRF_RT_REG_DWORD, nullptr, &app, &size) == ERROR_SUCCESS && app)
        return "a Steam game is open";
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W entry{sizeof entry};
    const char* busy = nullptr;
    for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry))
        if (!_wcsicmp(entry.szExeFile, L"DS2.exe")) busy = "DS2.exe is open";
    CloseHandle(all);
    return busy;
}

ComPtr<IDXGIAdapter> Adapter(bool software) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    Must(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "DXGI");
    if (software) {
        Must(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "software Direct3D 12");
        return adapter;
    }
    for (UINT i = 0; factory->EnumAdapters(i, &adapter) == S_OK; ++i) {
        DXGI_ADAPTER_DESC desc{};
        adapter->GetDesc(&desc);
        if (desc.VendorId == 0x10de) return adapter;
        adapter.Reset();
    }
    throw std::runtime_error("no NVIDIA card here");
}

#ifdef DS2VR_WITH_DLSS
// Which file NGX really took: the driver may put another in its place, and then the numbers are about that one.
std::string Taken(const std::filesystem::path& folder) {
    const HMODULE module = GetModuleHandleW(L"nvngx_dlss.dll");
    wchar_t path[4096]{};
    Must(module && GetModuleFileNameW(module, path, 4096), "nvngx_dlss.dll is loaded");
    std::vector<std::uint8_t> bytes(GetFileVersionInfoSizeW(path, nullptr));
    VS_FIXEDFILEINFO* version = nullptr;
    UINT size = 0;
    Must(!bytes.empty() && GetFileVersionInfoW(path, 0, static_cast<DWORD>(bytes.size()), bytes.data()) &&
             VerQueryValueW(bytes.data(), L"\\", reinterpret_cast<void**>(&version), &size),
         "the version of nvngx_dlss.dll");
    std::error_code error;
    return std::format("DLSS {}.{}.{}{}", HIWORD(version->dwFileVersionMS), LOWORD(version->dwFileVersionMS), HIWORD(version->dwFileVersionLS),
                       std::filesystem::equivalent(path, folder / "nvngx_dlss.dll", error) ? "" : ", NOT the file from the folder given");
}
#endif

int Go(const Options& options) {
    const auto began = Bench::Clock::now();
    const auto say = [&](const std::string& line) {
        std::printf("%6.2f s  %s\n", std::chrono::duration<double>(Bench::Clock::now() - began).count(), line.c_str());
        std::fflush(stdout);
    };
    if (options.card)
        if (const char* busy = Busy()) {
            say(std::format("nothing was run: {}", busy));
            return 75;
        }
#ifndef DS2VR_WITH_DLSS
    if (options.card) throw std::runtime_error("built without the DLSS SDK (DS2VR_DLSS_SDK): it can only rehearse");
#endif
    Card card(Adapter(options.software).Get());
    std::unique_ptr<Upscaler> upscaler;
#ifdef DS2VR_WITH_DLSS
    if (options.card) {
        const auto notes = std::filesystem::temp_directory_path() / "dlss_queues";
        std::filesystem::create_directories(notes);
        upscaler = StartDlss(card.device(), std::filesystem::absolute(options.dlss), notes);
    }
#endif
    if (!upscaler) upscaler = std::make_unique<StandIn>(card);
    Bench bench(card, *upscaler, options.shape);
    bench.StopAt(began + seconds(options.seconds));
    const Sizes& eye = options.shape.eye;
    say(std::format("{}, an eye from {}x{} to {}x{}", options.card ? "the real card" : "software and a stand-in for DLSS: the times mean nothing", eye.in_width,
                    eye.in_height, eye.out_width, eye.out_height));
    const Answers answers = Ask(bench, options.wanted, say);
#ifdef DS2VR_WITH_DLSS
    if (options.card) say(Taken(options.dlss));
#endif
    say(answers.whole ? "done" : "not all of it was asked");
    return !answers.whole ? 3 : answers.same() ? 0 : 2;
}

}  // namespace

int main(int count, char** words) {
    try {
        return Go(Read(count, words));
    } catch (const std::exception& error) {
        std::printf("%s\n", error.what());
        return 1;
    }
}
