#pragma once

#include <d3d11.h>

namespace camera_window {
struct Error {
    const char* message;
};

void save_texture_png(ID3D11Texture2D& texture, UINT width, UINT height, const wchar_t* path);
}  // namespace camera_window
