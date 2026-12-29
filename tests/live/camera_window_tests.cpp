#include "camera_window_png.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <string_view>

namespace {
using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* message) {
    if (FAILED(result)) {
        throw camera_window::Error{message};
    }
}

void test_png(const wchar_t* path) {
    ComPtr<ID3D11Device> device;
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                            D3D11_SDK_VERSION, &device, nullptr, nullptr), "cannot create WARP device");
    // Different colors on each row, non-opaque alpha, and a third column outside the content.
    constexpr std::array<unsigned char, 24> bgra{
        1, 2, 3, 0, 10, 20, 30, 100, 14, 15, 16, 255,
        40, 50, 60, 90, 100, 110, 120, 200, 24, 25, 26, 255,
    };
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 3;
    desc.Height = 2;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    const D3D11_SUBRESOURCE_DATA source{bgra.data(), 12, 0};
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, &source, &texture), "cannot create synthetic texture");

    // A protected or unrendered surface can return a solid black frame. Ignore alpha and pixels outside the crop.
    constexpr std::array<unsigned char, 24> blank{
        0, 0, 0, 0, 0, 0, 0, 100, 1, 2, 3, 255,
        0, 0, 0, 230, 0, 0, 0, 20, 1, 2, 3, 255,
    };
    const D3D11_SUBRESOURCE_DATA empty{blank.data(), 12, 0};
    ComPtr<ID3D11Texture2D> black;
    check(device->CreateTexture2D(&desc, &empty, &black), "cannot create black texture");
    try {
        camera_window::save_texture_png(*black.Get(), 2, 2, path);
        throw camera_window::Error{"black capture was accepted"};
    } catch (const camera_window::Error& error) {
        if (std::string_view(error.message) != "captured window is entirely black") throw;
    }

    camera_window::save_texture_png(*texture.Get(), 2, 2, path);
    try {
        camera_window::save_texture_png(*texture.Get(), 1, 1, path);
        throw camera_window::Error{"PNG writer replaced existing evidence"};
    } catch (const camera_window::Error& error) {
        if (std::string_view(error.message) != "output PNG already exists") {
            throw;
        }
    }

    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)),
          "cannot start test image decoder");
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder),
          "cannot decode saved PNG");
    GUID format{};
    check(decoder->GetContainerFormat(&format), "cannot read container format");
    if (format != GUID_ContainerFormatPng) {
        throw camera_window::Error{"encoded file is not PNG"};
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, &frame), "cannot decode PNG frame");
    UINT width{}, height{};
    check(frame->GetSize(&width, &height), "cannot read PNG dimensions");
    if (width != 2 || height != 2) {
        throw camera_window::Error{"PNG did not match content dimensions"};
    }
    ComPtr<IWICFormatConverter> convert;
    check(wic->CreateFormatConverter(&convert), "cannot create test pixel converter");
    check(convert->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0,
                              WICBitmapPaletteTypeCustom), "cannot read decoded pixel format");
    std::array<unsigned char, 12> pixels{};
    check(convert->CopyPixels(nullptr, 6, static_cast<UINT>(pixels.size()), pixels.data()), "cannot read PNG pixels");
    constexpr std::array<unsigned char, 12> expected{1, 2, 3, 10, 20, 30, 40, 50, 60, 100, 110, 120};
    if (pixels != expected) {
        throw camera_window::Error{"decoded pixels differ from synthetic texture"};
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        std::fputs("cannot start PNG test\n", stderr);
        return 1;
    }
    int result = 0;
    try {
        test_png(argv[1]);
    } catch (const camera_window::Error& error) {
        std::fprintf(stderr, "%s\n", error.message);
        result = 1;
    }
    CoUninitialize();
    return result;
}
