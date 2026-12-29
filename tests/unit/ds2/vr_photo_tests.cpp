// The photo: what of an eye it shows, and one from a texture to a file, on software Direct3D.
#include "ds2/vr_photo.h"

#include <windows.h>
#include <wincodec.h>

#include <cmath>
#include <filesystem>

#include "../render/region_bench.h"
#include "render/still_picture.h"

using namespace bench;

namespace {

constexpr UINT kWidth = 400, kHeight = 440;
constexpr ds2::PhotoSize kSize{kWidth, kHeight};
const XrFovf kEye{-std::atan(1.2f), std::atan(.8f), std::atan(1.f), -std::atan(1.2f)};  // 200 pixels for each unit, the middle at 240, 200
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;

bool Is(const std::optional<render::Snapshot::Part>& part, int x, int y, int width, int height) {
    const auto near_to = [](UINT a, int b) { return std::abs(static_cast<int>(a) - b) <= 2; };
    return part && near_to(part->x, x) && near_to(part->y, y) && near_to(part->width, width) && near_to(part->height, height);
}

void Parts() {
    Must(Is(ds2::PhotoPart(kEye, kSize, kSize), 80, 80, 320, 240), "as wide to both sides as the narrower one, four by three");
    Must(!ds2::PhotoPart({}, kSize, kSize), "a view of nothing has no photo");

    // The headset's image goes on past the eye's picture, black at both sides and above and below.
    Must(Is(ds2::PhotoPart(kEye, kSize, {600, 500}), 180, 110, 320, 240), "the border stays out of it");
    Must(Is(ds2::PhotoPart(kEye, kSize, {600, 440}), 180, 80, 320, 240), "a border at both sides alone");
    Must(!ds2::PhotoPart(kEye, kSize, {390, 440}) && !ds2::PhotoPart(kEye, {}, kSize), "a picture that does not fit its image");
    const auto size = [](UINT width, UINT height) { return ds2::SizeOf({0, 0, width, height}); };
    Must(size(320, 240).width == 320 && size(320, 240).height == 240, "square pixels stay as they are");
    Must(size(320, 222).width == 320 && size(320, 222).height == 240 && size(300, 240).width == 320 && size(300, 240).height == 240, "others become so");

}

void Folders() {
    const std::filesystem::path own = L"C:\\Users\\somebody", moved = L"E:\\Cloud\\Pictures", trial = L"D:\\runs\\7\\profile";
    Must(ds2::PicturesFor(false, own, own, moved) == moved && ds2::PicturesFor(false, {}, own, moved) == moved, "a game that he opens himself");
    Must(ds2::PicturesFor(true, trial, own, moved) == moved, "a headset session, though its profile is private");
    Must(ds2::PicturesFor(false, trial, own, moved) == trial / L"Pictures", "a trial never reaches his pictures, not even moved ones");

    // The same with this process's own variables. Nothing is made there.
    wchar_t before[MAX_PATH]{};
    GetEnvironmentVariableW(L"USERPROFILE", before, MAX_PATH);
    SetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr);
    const auto his = ds2::PhotoFolder();
    SetEnvironmentVariableW(L"USERPROFILE", trial.c_str());
    Must(ds2::PhotoFolder() == trial / L"Pictures" / L"Death Stranding 2 VR", "a changed profile is a trial's");
    SetEnvironmentVariableW(L"DS2VR_HEADSET", L"D:\\runs\\7");
    Must(!his.empty() && ds2::PhotoFolder() == his, "and in the headset it is his again");
    SetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr);
    SetEnvironmentVariableW(L"USERPROFILE", before);
}

std::vector<Pixel> Load(const std::filesystem::path& file, UINT& width, UINT& height) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> rgba;
    Must(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
         SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
         SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &rgba)) &&
         SUCCEEDED(rgba->GetSize(&width, &height)), "the file is a picture");
    std::vector<Pixel> pixels(width * height);
    Must(SUCCEEDED(rgba->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data()))), "its pixels");
    return pixels;
}

}  // namespace

int main() {
    Parts();
    Folders();
    Must(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM");
    const auto folder = std::filesystem::temp_directory_path() / ("ds2vr_photo_" + std::to_string(GetCurrentProcessId())) / "deep";
    Gpu gpu;
    std::vector<Pixel> pixels(kWidth * kHeight);
    for (UINT y = 0; y < kHeight; ++y) for (UINT x = 0; x < kWidth; ++x) pixels[y * kWidth + x] = Bytes(x / 2, y / 2, 50, 255);
    const auto drawn = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, pixels, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto image = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
    gpu.list->CopyResource(image.Get(), drawn.Get());
    gpu.Barrier(image.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kTarget);
    gpu.Finish();

    ds2::VrPhoto photo([&] { return folder; });
    bool finished = false;
    std::string said;
    std::uint64_t now = 1000;
    int shutters = 0;
    const auto step = [&](bool ran = true) {
        photo.Copy(gpu.list.Get(), image.Get(), kEye, kSize);
        gpu.Finish();
        photo.Submitted(ran, 7);
        said += photo.Follow(now += 11, [&](UINT64 list) { return Must(list == 7, "it asks for its own list"), finished; });
        shutters += photo.TakeShutter();
        Sleep(5);
    };
    for (int i = 0; i < 10; ++i) step();
    Must(!shutters && said.empty() && !std::filesystem::exists(folder), "nothing is taken unasked");
    photo.Ask(now);
    for (int i = 0; i < 100 && !shutters; ++i) step();
    Must(shutters == 1 && said.empty() && !std::filesystem::exists(folder), "the picture is copied, and waits for the card");
    photo.Ask(now);
    finished = true;
    for (int i = 0; i < 400 && said.empty(); ++i) step();
    Must(said.starts_with("photo: saved ") && photo.saved() == 1 && shutters == 1, "one file, for one wish");
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) files.push_back(entry.path());
    Must(files.size() == 1 && files[0].extension() == ".png" && said == "photo: saved " + files[0].filename().string(), "under the name that the log gives");
    UINT width = 0, height = 0;
    const auto kept = Load(files[0], width, height);
    const auto part = ds2::PhotoPart(kEye, kSize, kSize);
    Must(width == part->width && height == part->height, "of the size of its part");
    Must(kept[0] == pixels[part->y * kWidth + part->x] &&
         kept[width * height - 1] == pixels[(part->y + height - 1) * kWidth + part->x + width - 1], "and shows that part");

    // Two more: a list that never ran, and a world that never comes.
    said.clear();
    photo.Ask(now);
    for (int i = 0; i < 100; ++i) step(false);
    Must(shutters == 1 && photo.saved() == 1 && said.empty(), "a list that did not run is no photo");
    photo.Ask(now);
    for (int i = 0; i < 200; ++i) said += photo.Follow(now += 11, [](UINT64) { return true; });
    Must(said == "photo: no picture of the world to take" && !photo.TakeShutter(), "a wish does not wait for later");
    // From the wheel: three seconds later, counted down by the second.
    const auto shutters_before = shutters;
    std::uint64_t took = 0;
    std::vector<unsigned> numbers;
    const auto chosen = now;
    said.clear();
    photo.AskSoon(now);
    for (int i = 0; i < 1000 && said.empty(); ++i) {
        step();
        if (photo.TakeCount()) {
            numbers.push_back(photo.left(now));
            const auto since = now - chosen, due = std::uint64_t{1000} * (3 - numbers.back());
            Must(since >= due && since < due + 30, "each number at its second");
        }
        if (!took && shutters > shutters_before) took = now;
    }
    Must(said.starts_with("photo: saved ") && shutters == shutters_before + 1, "the photo comes by itself");
    Must(numbers == std::vector<unsigned>{3, 2, 1} && !photo.left(now), "after 3, 2 and 1, each told once");
    Must(took - chosen >= 3000, "not before the arm had time to go down");
    photo.AskSoon(now);
    step();
    photo.Ask(now);
    for (int i = 0; i < 100 && shutters == shutters_before + 1; ++i) step();
    Must(shutters == shutters_before + 2 && !photo.left(now), "one that is asked for at once does not wait for it");
    for (int i = 0; i < 300; ++i) step();
    Must(shutters == shutters_before + 2, "nor is it taken twice");
    photo.AskSoon(now);
    photo.Close();
    Must(photo.Follow(now + 3000, [](UINT64) { return true; }).empty() && !photo.TakeCount() && !photo.left(now) && photo.Follow(now + 9000, [](UINT64) { return true; }).empty(),
         "nor after the end of the session");
    photo.Ask(now);
    photo.Close();
    Must(photo.Follow(now + 5000, [](UINT64) { return true; }).empty(), "the end of the session forgets it");

    // In a wider image, with pixels that are higher than wide: the file shows the same part of the ramp, without black, four by three.
    constexpr UINT kAside = 100, kAbove = 30, kImage = kWidth + 2 * kAside, kLines = kHeight + 2 * kAbove;
    std::vector<Pixel> wider(kImage * kLines, Bytes(0, 0, 0, 255));
    for (UINT y = 0; y < kHeight; ++y) for (UINT x = 0; x < kWidth; ++x) wider[(y + kAbove) * kImage + x + kAside] = pixels[y * kWidth + x];
    const auto shown = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kImage, wider, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto bordered = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, kImage, kLines, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST);
    gpu.list->CopyResource(bordered.Get(), shown.Get());
    gpu.Barrier(bordered.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kTarget);
    gpu.Finish();
    const XrFovf high{kEye.angleLeft, kEye.angleRight, std::atan(1.2f), -std::atan(1.44f)};  // 200 pixels across for each unit, 166.7 up
    said.clear();
    photo.Ask(now);
    for (int i = 0; i < 400 && said.empty(); ++i) {
        photo.Copy(gpu.list.Get(), bordered.Get(), high, kSize);
        gpu.Finish();
        photo.Submitted(true, 8);
        said = photo.Follow(now += 1, [](UINT64) { return true; });
        Sleep(5);
    }
    Must(said.starts_with("photo: saved "), "the picture from the wider image is saved");
    const auto second = Load(folder / said.substr(13), width, height);
    Must(width == 320 && height == 240, "four by three though the part has 320 by 200 pixels");
    const auto ramp = [&](UINT x, UINT y, int red, int green) {
        const auto* at = reinterpret_cast<const BYTE*>(&second[y * width + x]);
        return std::abs(at[0] - red) <= 3 && std::abs(at[1] - green) <= 3 && std::abs(at[2] - 50) <= 1;
    };
    Must(ramp(0, 0, 40, 50) && ramp(319, 0, 199, 50) && ramp(0, 239, 40, 149) && ramp(319, 239, 199, 149) && ramp(160, 120, 120, 100), "and shows that part to its corners");

    // The same photo for the wrist: the whole of it with a border, once, and onto the headset's image as it is.
    const auto thumb = photo.TakeSmall();
    constexpr UINT kSmallWide = ds2::VrPhoto::kSmallWidth, kSmallHigh = ds2::VrPhoto::kSmallHeight;
    Must(thumb.size() == std::size_t{kSmallWide} * kSmallHigh && photo.TakeSmall().empty(), "a small picture for one photo");
    const auto shows = [&](const auto& picture, UINT x, UINT y, int red, int green) {
        const auto* at = reinterpret_cast<const BYTE*>(&picture[y * kSmallWide + x]);
        return std::abs(at[0] - red) <= 3 && std::abs(at[1] - green) <= 3 && std::abs(at[2] - 50) <= 1 && at[3] == 255;
    };
    Must(thumb[0] == 0xFFE6E6E6 && thumb[7 * kSmallWide + 300] == 0xFFE6E6E6 && thumb.back() == 0xFFE6E6E6, "with a light border");
    Must(shows(thumb, 8, 8, 40, 50) && shows(thumb, kSmallWide - 9, 8, 199, 50) && shows(thumb, 8, kSmallHigh - 9, 40, 149) &&
         shows(thumb, kSmallWide - 9, kSmallHigh - 9, 199, 149), ("and all that the photo shows: " + std::to_string(thumb[8 * kSmallWide + 8]) + " " + std::to_string(thumb[9 * kSmallWide - 9]) + " " + std::to_string(thumb[(kSmallHigh - 9) * kSmallWide + 8])).c_str());
    std::string why;
    const auto still = render::StillPicture::Create(gpu.device.Get(), kSmallWide, kSmallHigh, why);
    Must(still && !still->Fill({thumb.data(), 100}) && still->Fill(thumb), "the bytes of a whole picture");
    const auto wrist = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kSmallWide, kSmallHigh, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    Must(!still->Record(gpu.list.Get(), image.Get()) && still->Record(gpu.list.Get(), wrist.Get()), "onto an image of its size alone");
    gpu.Finish();
    Must(gpu.Read(wrist.Get(), kTarget) == std::vector<Pixel>(thumb.begin(), thumb.end()), "byte for byte");
    std::filesystem::remove_all(folder.parent_path());
    CoUninitialize();
    std::puts("vr_photo: ok");
}
