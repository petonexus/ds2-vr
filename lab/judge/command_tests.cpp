// Proof of the command line: real PNG files in, one line out, the program's exit code, and how long it takes.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <utility>

#include "command.h"
#include "test_support.h"

namespace judge::test {
namespace {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using synthetic::Scene;

void WritePng(const fs::path& file, const Picture& picture) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppRGB;
    const bool done =
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(picture.width, picture.height)) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) &&
        SUCCEEDED(frame->WritePixels(picture.height, picture.width * 3, static_cast<UINT>(picture.rgb.size()),
                                     const_cast<BYTE*>(picture.rgb.data()))) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    if (!done) Check(false, "writes " + file.filename().string());
}

struct Run {
    int code = -1;
    std::string line;
    double seconds = 0;
};

// The program itself, as an agent runs it.
Run Exe(const std::string& exe, const std::vector<fs::path>& words) {
    std::wstring command = L"\"\"" + fs::path(exe).wstring() + L"\"";
    for (const fs::path& word : words) command += L" \"" + word.wstring() + L"\"";
    command += L"\"";
    Run run;
    const auto start = std::chrono::steady_clock::now();
    FILE* pipe = _wpopen(command.c_str(), L"r");
    char text[8192];
    while (pipe && std::fgets(text, sizeof text, pipe)) run.line += text;
    run.code = pipe ? _pclose(pipe) : -1;
    run.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    while (!run.line.empty() && (run.line.back() == '\n' || run.line.back() == '\r')) run.line.pop_back();
    return run;
}

// The same words, by the function.
Run Call(const std::vector<fs::path>& words) {
    std::vector<std::wstring> args;
    for (const fs::path& word : words) args.push_back(word.wstring());
    Run run;
    const auto start = std::chrono::steady_clock::now();
    run.code = judge::Run(args, run.line);
    run.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return run;
}

bool Starts(const Run& run, std::string_view verdict) { return run.line.rfind("{\"verdict\": \"" + std::string(verdict) + "\"", 0) == 0; }

}  // namespace

void CommandTests(const char* judge_exe) {
    const fs::path folder = fs::temp_directory_path() / ("ds2vr_judge_tests_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto pair = [&](const std::string& name, const Eyes& eyes) {
        WritePng(folder / (name + "_left.png"), eyes.left);
        WritePng(folder / (name + "_right.png"), eyes.right);
    };
    const auto at = [&](const std::string& name) { return std::vector<fs::path>{folder / (name + "_left.png"), folder / (name + "_right.png")}; };
    const auto words = [&](std::vector<fs::path> first, std::initializer_list<std::vector<fs::path>> more = {}) {
        for (const auto& group : more) first.insert(first.end(), group.begin(), group.end());
        return first;
    };

    const Eyes now = synthetic::MakeEyes({});
    Scene before;
    before.seed = 99;
    pair("now", now);
    pair("before", synthetic::MakeEyes(before));
    pair("black", {synthetic::Solid(1032, 1104, 0), now.right});
    Scene outward;
    outward.lens_px = 0.1 * outward.width;
    outward.far_px = -6, outward.near_px = -36;
    pair("lens", synthetic::MakeEyes(outward));
    Scene one = {};
    one.far_px = 0, one.near_px = 0;
    pair("one", synthetic::MakeEyes(one));
    one.noise_seed = 5;
    pair("one_before", synthetic::MakeEyes(one));

    auto good = Call(words({L"pair"}, {at("now")}));
    Check(good.code == 0 && Starts(good, "passed"), "pair of two PNG files: exit 0, " + good.line.substr(0, 60));
    const Run program = Exe(judge_exe, words({L"pair"}, {at("now")}));
    Check(program.code == 0 && program.line == good.line, "judge.exe says the same line and exits 0");
    std::printf("     %.0f ms for judge.exe on two PNGs of 1032 x 1104, %.0f ms for the function\n", program.seconds * 1000, good.seconds * 1000);

    const Run frozen = Exe(judge_exe, words({L"pair"}, {at("now"), {L"--previous"}, at("now")}));
    Check(frozen.code == 1 && Starts(frozen, "failed") && frozen.line.find("frozen") != std::string::npos, "a frozen picture: exit 1");
    const Run moved = Exe(judge_exe, words({L"pair"}, {at("now"), {L"--previous"}, at("before"), {L"--control"}, at("before")}));
    Check(moved.code == 0, "a previous pair that moved and a control: exit 0");
    const Run black = Exe(judge_exe, words({L"pair"}, {at("black")}));
    Check(black.code == 1 && black.line.find("left eye is black") != std::string::npos, "a black eye: exit 1");
    const Run lens = Exe(judge_exe, words({L"pair"}, {at("lens"), {L"--lens", L"1.1", L"0.9", L"0.9", L"1.1"}}));
    Check(lens.code == 1 && lens.line.find("inverted") != std::string::npos, "the lens given on the command line is used: exit 1");
    const Run same = Exe(judge_exe, words({L"same"}, {at("one"), {L"--control"}, at("one_before")}));
    Check(same.code == 0 && Starts(same, "passed"), "same with a control: exit 0");

    // Whatever cannot be read or understood is "could not tell", never a pass and never a failure of the mod.
    const Run missing = Exe(judge_exe, {L"pair", folder / "none.png", folder / "now_right.png"});
    Check(missing.code == 2 && Starts(missing, "unknown") && missing.line.find("no such file") != std::string::npos, "a missing file: exit 2");
    std::ofstream(folder / "text.png") << "this is not a picture";
    const Run text = Exe(judge_exe, {L"pair", folder / "text.png", folder / "now_right.png"});
    Check(text.code == 2 && text.line.find("not a picture") != std::string::npos, "a file that is not a picture: exit 2");
    WritePng(folder / "small.png", synthetic::Solid(300, 300, 90));
    const Run sizes = Exe(judge_exe, {L"pair", folder / "small.png", folder / "now_right.png"});
    Check(sizes.code == 2 && sizes.line.find("not the same size") != std::string::npos, "eyes of different sizes: exit 2");
    const Run control_size = Exe(judge_exe, words({L"pair"}, {at("now"), {L"--control"}, {folder / "small.png", folder / "small.png"}}));
    Check(control_size.code == 2, "a control of another size: exit 2");
    const Run usage = Exe(judge_exe, {L"pair", folder / "now_left.png"});
    Check(usage.code == 2 && usage.line.find("usage") != std::string::npos, "a command that is not one: exit 2 and the usage");
    Check(Exe(judge_exe, {L"same", folder / "now_left.png", folder / "now_right.png", L"--previous", folder / "now_left.png", folder / "now_right.png"}).code == 2,
          "--previous belongs to pair only");
    Check(Exe(judge_exe, words({L"pair"}, {at("now"), {L"--lens", L"1", L"1", L"0", L"1"}})).code == 2, "a lens tangent that is not positive: exit 2");
    const std::vector<fs::path> level{L"--lens", L"1", L"1", L"1", L"1"};
    const Run still = Exe(judge_exe, words({L"turned"}, {at("now"), {L"--previous"}, at("now"), level, {L"--yaw", L"0", L"--up", L"1", L"1"}}));
    Check(still.code == 0, "turned: the same pictures and no turn pass, " + still.line);
    Check(Exe(judge_exe, words({L"turned"}, {at("now"), {L"--previous"}, at("now"), level})).code == 2, "turned needs the turn: exit 2");

    // The size the judge is meant for at the top: twice the width and the height, and four times the pixels.
    Scene large;
    large.width = 2064, large.height = 2208, large.far_px = 12, large.near_px = 72;
    pair("large", synthetic::MakeEyes(large));
    const Run big = Exe(judge_exe, words({L"pair"}, {at("large")}));
    Check(big.code == 0, "a pair of 2064 x 2208: exit 0");
    std::printf("     %.0f ms for judge.exe on two PNGs of 2064 x 2208\n", big.seconds * 1000);
    std::error_code kept;  // a scanner may still read a picture: that is no fault of the judge
    fs::remove_all(folder, kept);
}

}  // namespace judge::test
