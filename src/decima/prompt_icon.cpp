#include "decima/prompt_icon.h"

#include "decima/memory.h"

namespace decima {

bool HasButtonPicture(const void* icon, std::uint8_t hold) noexcept {
    std::uintptr_t picture = 0;
    return icon && hold <= 1 && ReadMemory(reinterpret_cast<std::uintptr_t>(icon) + PictureAt(hold), picture) && picture;
}

}  // namespace decima
