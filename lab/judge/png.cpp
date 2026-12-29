#include "png.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <filesystem>

namespace judge {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kMostPixels = 100u * 1000 * 1000;

// Windows Imaging needs COM on the calling thread for as long as the pictures live.
class Com {
public:
    Com() : started_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~Com() {
        if (started_) CoUninitialize();
    }

private:
    bool started_;
};

}  // namespace

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
    return out;
}

bool LoadPicture(const std::wstring& path, Picture& picture, std::string& why) {
    const std::string name = Narrow(path);
    std::error_code missing;
    if (!std::filesystem::is_regular_file(path, missing)) {
        why = "no such file: " + name;
        return false;
    }
    const Com com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgb;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
        why = "Windows Imaging is not available";
        return false;
    }
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&rgb)) ||
        FAILED(rgb->Initialize(frame.Get(), GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone, nullptr, 0,
                               WICBitmapPaletteTypeCustom)) ||
        FAILED(rgb->GetSize(&width, &height)) || width == 0 || height == 0) {
        why = "not a picture Windows can read: " + name;
        return false;
    }
    if (height > kMostPixels / width) {
        why = "picture too large: " + name;
        return false;
    }
    picture.width = static_cast<int>(width);
    picture.height = static_cast<int>(height);
    picture.rgb.resize(static_cast<std::size_t>(width) * height * 3);
    if (FAILED(rgb->CopyPixels(nullptr, width * 3, static_cast<UINT>(picture.rgb.size()), picture.rgb.data()))) {
        why = "the picture is damaged: " + name;
        return false;
    }
    return true;
}

}  // namespace judge
