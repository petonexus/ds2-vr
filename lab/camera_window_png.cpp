#include "camera_window_png.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <limits>
#include <string>
#include <thread>

namespace camera_window {
namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void check(HRESULT result, const char* message) {
    if (FAILED(result)) {
        throw Error{message};
    }
}

struct Unmap {
    ID3D11DeviceContext& context;
    ID3D11Texture2D& texture;
    ~Unmap() { context.Unmap(&texture, 0); }
};

ComPtr<IStream> encode_png(UINT width, UINT height, const D3D11_MAPPED_SUBRESOURCE& mapped) {
    if (mapped.RowPitch < width * 4 || mapped.RowPitch > std::numeric_limits<UINT>::max() / height) {
        throw Error{"capture texture has invalid row pitch"};
    }
    bool black = true;
    for (UINT y = 0; black && y < height; ++y) {
        const auto row = static_cast<const BYTE*>(mapped.pData) + y * mapped.RowPitch;
        for (UINT x = 0; x < width; ++x) {
            const auto pixel = row + 4 * x;
            if (pixel[0] || pixel[1] || pixel[2]) {
                black = false;
                break;
            }
        }
    }
    if (black) throw Error{"captured window is entirely black"};

    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr, TRUE, &stream), "cannot create PNG memory stream");

    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)),
          "cannot start Windows image encoder");
    ComPtr<IWICBitmap> bitmap;
    // Treat the fourth byte as padding so compositor alpha cannot hide the captured RGB values.
    check(wic->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGR, mapped.RowPitch,
                                      mapped.RowPitch * height, static_cast<BYTE*>(mapped.pData), &bitmap),
          "cannot read captured pixel rows");
    ComPtr<IWICFormatConverter> pixels;
    check(wic->CreateFormatConverter(&pixels), "cannot create PNG pixel converter");
    check(pixels->Initialize(bitmap.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0,
                             WICBitmapPaletteTypeCustom), "cannot convert captured pixels");

    ComPtr<IWICBitmapEncoder> encoder;
    check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "cannot create PNG encoder");
    check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "cannot initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame, nullptr), "cannot create PNG frame");
    check(frame->Initialize(nullptr), "cannot initialize PNG frame");
    check(frame->SetSize(width, height), "cannot set PNG dimensions");
    auto format = GUID_WICPixelFormat24bppBGR;
    check(frame->SetPixelFormat(&format), "cannot set PNG pixel format");
    if (format != GUID_WICPixelFormat24bppBGR) {
        throw Error{"PNG encoder does not support RGB output"};
    }
    check(frame->WriteSource(pixels.Get(), nullptr), "cannot encode captured pixels");
    check(frame->Commit(), "cannot finish PNG frame");
    check(encoder->Commit(), "cannot finish PNG stream");
    return stream;
}

void publish_png(IStream& stream, const wchar_t* path) {
    STATSTG info{};
    check(stream.Stat(&info, STATFLAG_NONAME), "cannot measure PNG stream");
    if (info.cbSize.HighPart || !info.cbSize.LowPart) {
        throw Error{"encoded PNG has unsupported size"};
    }
    HGLOBAL data{};
    check(GetHGlobalFromStream(&stream, &data), "cannot open encoded PNG");
    GUID id{};
    check(CoCreateGuid(&id), "cannot name temporary PNG");
    wchar_t basename[39]{};
    if (!StringFromGUID2(id, basename, static_cast<int>(std::size(basename)))) {
        throw Error{"cannot name temporary PNG"};
    }
    const auto temporary = std::filesystem::path(path).parent_path() / (std::wstring(basename) + L".tmp");

    const void* bytes = GlobalLock(data);
    if (!bytes) {
        throw Error{"cannot read encoded PNG"};
    }
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        GlobalUnlock(data);
        throw Error{"cannot create temporary PNG in output folder"};
    }
    DWORD written{};
    const BOOL ok = WriteFile(file, bytes, info.cbSize.LowPart, &written, nullptr);
    const BOOL closed = CloseHandle(file);
    GlobalUnlock(data);
    if (!ok || written != info.cbSize.LowPart || !closed) {
        DeleteFileW(temporary.c_str());
        throw Error{"cannot write temporary PNG"};
    }
    if (!MoveFileExW(temporary.c_str(), path, 0)) {
        const DWORD error = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
            throw Error{"output PNG already exists"};
        }
        throw Error{"cannot move PNG to output path"};
    }
}

}  // namespace

void save_texture_png(ID3D11Texture2D& texture, UINT width, UINT height, const wchar_t* path) {
    D3D11_TEXTURE2D_DESC desc{};
    texture.GetDesc(&desc);
    if (!width || !height || width > desc.Width || height > desc.Height) {
        throw Error{"capture size exceeds texture dimensions"};
    }
    if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.MipLevels != 1 || desc.ArraySize != 1 ||
        desc.SampleDesc.Count != 1) {
        throw Error{"capture texture has unsupported format"};
    }

    ComPtr<ID3D11Device> device;
    texture.GetDevice(&device);
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    desc.Width = width;
    desc.Height = height;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    check(device->CreateTexture2D(&desc, nullptr, &staging), "cannot allocate capture readback texture");
    const D3D11_BOX content{0, 0, 0, width, height, 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, &texture, 0, &content);
    context->Flush();

    D3D11_MAPPED_SUBRESOURCE mapped{};
    const auto deadline = Clock::now() + 2s;
    for (;;) {
        const auto result = context->Map(staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result != DXGI_ERROR_WAS_STILL_DRAWING) {
            check(result, "cannot read back capture texture");
            break;
        }
        if (Clock::now() >= deadline) {
            throw Error{"timed out reading back capture texture"};
        }
        std::this_thread::sleep_until(std::min(Clock::now() + 1ms, deadline));
    }
    const Unmap unmap{*context.Get(), *staging.Get()};
    auto png = encode_png(width, height, mapped);
    publish_png(*png.Get(), path);
}

}  // namespace camera_window
