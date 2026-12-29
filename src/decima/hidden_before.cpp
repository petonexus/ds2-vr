#include "decima/hidden_before.h"

#include <windows.h>

#include <cstring>
#include <utility>

namespace decima::hidden {

const void* FirstView::Of(const void* record, EyeRecord& copy, const void* renderer) noexcept {
    if (std::exchange(renderer_, renderer) != renderer) now_ = before_ = {};
    SIZE_T read = 0;
    if (!record || !ReadProcessMemory(GetCurrentProcess(), record, copy.bytes.data(), copy.bytes.size(), &read) || read != copy.bytes.size()) return Reset(), record;
    Saw saw;
    saw.known = true;
    std::memcpy(&saw.frame, copy.bytes.data() + kFrame, sizeof saw.frame);
    std::memcpy(saw.camera.data(), copy.bytes.data() + kCamera, kCameraBytes);
    if (!now_.known || now_.frame != saw.frame) before_ = now_;  // the same frame may ask twice
    now_ = saw;
    auto* told = copy.bytes.data() + kCameraBefore;
    if (!before_.known || before_.frame + 1 != saw.frame || !std::memcmp(told, before_.camera.data(), kCameraBytes)) return record;
    std::memcpy(told, before_.camera.data(), kCameraBytes);
    return copy.bytes.data();
}

}  // namespace decima::hidden
