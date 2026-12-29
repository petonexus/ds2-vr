// A picture of our own in the game's interface: a UITexture made from pixels, as the game makes one of a downloaded image
// (0x6B97A0) and of a drawn one (0x176ACC0). Nothing of the game's own pictures is touched.
//
// The steps are the game's: a texture on the card, the pixels copied to it, a Texture that holds it and a UITexture that holds that.
// The first of the two makers runs on a thread of its own, so the calls need no certain one.
#pragma once

#include <cstddef>
#include <cstdint>

#include "decima/signatures.h"

namespace decima {

inline constexpr Signature kMakeCardTexture{
    "Render factory, texture on the card",
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 60 B9 88 01 00 00 41 8B F1 49 8B E8 48 8B FA E8 ?? ?? ?? ?? "
    "48 85 C0 74 0D 48 8B C8 E8 ?? ?? ?? ?? 48 8B D8 EB 02 33 DB 8B 84 24 A8 00 00 00 33 D2"};
inline constexpr Signature kCopyToCard{
    "Texture on the card, pixels of its first size",
    "48 8B C4 48 89 58 08 48 89 68 10 48 89 70 18 57 48 81 EC 90 00 00 00 33 ED"};
inline constexpr Signature kNewTexture{
    "Texture made empty", "48 85 D2 74 38 33 C9 48 8D 05 ?? ?? ?? ?? 48 89 4A 10 48 89 4A 18 48 89 4A 20 48 89 4A 28"};
inline constexpr Signature kFillTexture{
    "Texture given its texture on the card", "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B FA 49 8B F0"};
inline constexpr Signature kNewUiTexture{
    "UITexture made of a Texture", "48 89 5C 24 10 57 48 83 EC 20 48 8B D9 48 8D 05 ?? ?? ?? ?? 33 C9 48 8B FA"};

class UiPictures {
public:
    // Where the five functions of the game are. With one of them unknown there is no picture.
    template <typename Find>
    bool Resolve(Find&& find) {
        make_ = reinterpret_cast<MakeCardTexture*>(find(kMakeCardTexture));
        copy_ = reinterpret_cast<CopyToCard*>(find(kCopyToCard));
        texture_ = reinterpret_cast<NewTexture*>(find(kNewTexture));
        fill_ = reinterpret_cast<FillTexture*>(find(kFillTexture));
        ui_ = reinterpret_cast<NewUiTexture*>(find(kNewUiTexture));
        return ready();
    }
    bool ready() const { return make_ && copy_ && texture_ && fill_ && ui_; }

    // A UITexture (0x6065810) of `size` by `size` pixels, four bytes each: red, green, blue, alpha. Null when the game made none.
    // It is kept for good, in memory of the process: a line of text may hold it for longer than this version of the mod runs.
    const void* Make(const std::uint8_t* pixels, std::uint32_t size) const;

private:
    struct Size {
        std::uint32_t width, height, format;
    };
    using MakeCardTexture = void*(void* unused, void** made, const Size* size, std::uint32_t further_sizes, std::uint32_t use,
                                  std::uint32_t srgb, std::uint32_t, std::uint32_t, std::uint32_t);
    using CopyToCard = void(void* card, void* unused, const void* pixels, std::uint32_t row, std::uint32_t format);
    using NewTexture = void*(void* unused, void* memory);
    using FillTexture = void(void* texture, void* card, const std::uint32_t* padding);
    using NewUiTexture = void*(void* memory, void* texture);

    MakeCardTexture* make_ = nullptr;
    CopyToCard* copy_ = nullptr;
    NewTexture* texture_ = nullptr;
    FillTexture* fill_ = nullptr;
    NewUiTexture* ui_ = nullptr;
};

// `kObjectName`: the ObjectUUID of every RTTIRefObject, 16 bytes.
inline constexpr std::size_t kUiTextureUsers = 8, kObjectName = 0x10, kUiTextureWidth = 0x24, kUiTextureHeight = 0x28;

}  // namespace decima
