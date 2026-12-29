// The game's own post effects that a pair of eyes is drawn without, and the switch they share. DS2 1.10.89.0.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "decima/signatures.h"

namespace decima::post {

// The options apply (`0x670AC0`) reads the mask of post effects with this six-byte `mov edx, [rip + displacement]`, at the start of
// the match, and writes it back from the options: motion blur 0x1, bloom 0x4, vignette 0x40. Nothing else writes it. The post
// chain of each view copies it every frame, and hands grain, distortion and chromatic aberration on to the final pass.
inline constexpr Signature kMaskLoad{
    "Post effects mask, options apply load", "8B 15 ?? ?? ?? ?? 8B C2 C5 FA 10 4B 70 C5 F8 2F 0D ?? ?? ?? ?? 0F 97 C1 83 C8 01 83 E2 FE"};
// The seven-byte `mov rcx, [rip + displacement]` at the start of the match loads the service whose virtual slot 0x120 gives the
// graphics options in use, which the options apply then reads.
inline constexpr Signature kServiceLoad{
    "Graphics options in use, service load",
    "48 8B 0D ?? ?? ?? ?? 48 8B 01 FF 90 20 01 00 00 45 33 C9 48 8D 0D ?? ?? ?? ?? 48 8B D0 45 33 C0 E8"};
// At the match a seven-byte `movzx eax, byte [rbx + 0x85]` is followed by a six-byte `mov byte [rip + displacement], al` that
// copies the lens flares option into its switch: the byte is at match + 13 + the displacement at match + 9.
inline constexpr Signature kFlaresStore{
    "Lens flares switch, options apply store",
    "0F B6 83 85 00 00 00 88 05 ?? ?? ?? ?? 48 85 F6 74 0C 8B 46 68 39 43 68 0F 84"};
inline constexpr Signature kBloom{"Bloom of a view", "4C 8B DC 55 53 57 41 54 41 55 41 56 41 57 49 8D AB 28 F3 FF FF"};
inline constexpr Signature kTrace{
    "Screen-space reflections for one view", "48 89 4C 24 08 53 56 57 41 54 41 56 48 81 EC 90 06 00 00 33 FF"};
using Trace = void(void*, std::uint8_t, void*, const void*, const void*, void*);

// The map passes no main view. The world shares main's result between the eyes.
constexpr std::uint8_t TraceForView(bool pair, std::uint8_t on, const void* main, const void* view) {
    return pair && main && main == view ? 0 : on;
}
// `bloom` is the view's bloom settings; it queues the lens dirt pass only when the float at `+0x270` (dirt strength) is above 0
// and the pointer at `+0x278` (dirt texture) is not null, and the game rebuilds those settings every frame.
using Bloom = void(void* node, void* unused, void* bloom, void* record, void* queue);
inline constexpr std::size_t kDirtStrengthAt = 0x270, kDirtTextureAt = 0x278;
// Builds a view's bloom curve, 128 colours that say how much of each brightness goes into the bloom, when the byte at `+0x10` of
// the bloom settings asks for one, and multiplies all of it by the float at `+0x280` (`0x2580C87`). Right before its only call the
// game puts a scale that is not 1 back to 1 and asks for a new curve (`0x782986`). So a scale written here lasts one frame.
inline constexpr Signature kBloomCurve{"Bloom curve of a view", "48 8B C4 57 48 81 EC E0 00 00 00 80 79 10 00 48 8B F9 0F 84"};
using BloomCurve = void(void* bloom, std::uint64_t unused);
inline constexpr std::size_t kCurveWantedAt = 0x10, kCurveScaleAt = 0x280;
// Reduce the haze around lamps at night to preserve visibility in the headset.
// 2026-12-22, with a quarter of it: better, "not 100% yet". The lamp itself never depends on this.
inline constexpr float kPairBloom = 0.1f;
// That slot is `lea rax, [rcx + 0x808]; ret`: the options are part of the service. Checked before they are read.
inline constexpr std::size_t kOptionsSlot = 0x120 / 8, kOptionsAt = 0x808, kOptionsBytes = 0x108;
inline constexpr std::uint8_t kOptionsGetter[] = {0x48, 0x8D, 0x81, 0x08, 0x08, 0x00, 0x00, 0xC3};

// Bits of the mask (the engine's EPostEffect). Motion blur smears every turn of the head and depth of field blurs what the eyes
// would focus on themselves. The others darken, blur, bend or speckle the picture around a centre of the screen, which in a pair
// is not where each eye looks: the right eye's rectangle is the whole picture.
inline constexpr std::uint32_t kMotionBlur = 0x1, kDepthOfField = 0x2, kGrain = 0x8, kRadialBlur = 0x20, kVignette = 0x40,
                               kDistortion = 0x10000, kChromaticAberration = 0x20000;
// All but motion blur and the vignette are set in the executable and only the mod writes them.
inline constexpr std::uint32_t kAlwaysOn = kDepthOfField | kGrain | kRadialBlur | kDistortion | kChromaticAberration;
inline constexpr std::uint32_t kOffInPair = kMotionBlur | kAlwaysOn | kVignette;
inline constexpr std::size_t kMotionBlurOption = 0x70;  // a float of the options, `MotionBlurScale`: on when above 0.01f
inline constexpr std::size_t kVignetteOption = 0x79;    // a byte of the options, `Vignette`: on unless 0
inline constexpr std::size_t kFlaresOption = 0x85;      // a byte of the options: the lens flares switch, copied as it is

// The mask a pair of eyes is drawn with: the game's, without the effects that a headset does not want. Bloom, colour and
// exposure stay.
constexpr std::uint32_t PairMask(std::uint32_t mask) noexcept { return mask & ~kOffInPair; }
// The mask as the game has it without the mod: motion blur and the vignette as the options say, the other bits that a pair takes
// away on. Unchanged when the options are not whole.
std::uint32_t OptionsMask(std::uint32_t mask, std::span<const std::byte> options) noexcept;

struct Sites {
    std::uint32_t* mask;
    void* const* service;
    std::uint8_t* flares = nullptr;
};
// From where the loads above are in the running game. Nothing when the mask or the service load is missing; the flares byte is
// null when its store is.
std::optional<Sites> SitesOf(const void* mask_load, const void* service_load, const void* flares_store) noexcept;
// The options in use, or null when the service is not there or its slot is not the getter it was read to be.
const std::byte* OptionsInUse(void* const* service) noexcept;
// Whether the options in use have the vignette on. Nothing when they cannot be read.
std::optional<bool> VignetteOption(void* const* service) noexcept;
// Whether the options in use have motion blur on: the float at 0x70 above 0.01f. Nothing when they cannot be read.
std::optional<bool> MotionBlurOption(void* const* service) noexcept;
// The lens flares byte of the options in use, as it is. Nothing when they cannot be read.
std::optional<std::uint8_t> FlaresOption(void* const* service) noexcept;
// The mask as it is now. Nothing when it cannot be read.
std::optional<std::uint32_t> ReadMask(const Sites& sites) noexcept;
// The lens flares byte as it is now. Nothing when there is none or it cannot be read.
std::optional<std::uint8_t> ReadFlares(const Sites& sites) noexcept;

// What the game has them set to without a pair: the seven bits, and the flares byte as it was last (or as the options now say).
struct Flat {
    std::uint32_t bits = kOffInPair;
    std::uint8_t flares = 1;
};

// Sets the seven bits of the mask, and the flares byte, for this frame, and no other: cleared while a pair is drawn, as the game
// has them otherwise. Without a pair `flat` is what they were set to last, and what they are set to when the options cannot be
// read; it starts as the executable has them, all seven bits and the flares on. Writes nothing that is as wanted. The mask it
// leaves, or nothing when it could not read or write it.
std::optional<std::uint32_t> Hold(const Sites& sites, bool pair, Flat& flat) noexcept;

// Asks for a curve with `share` of the game's bloom. False, with nothing written, when the settings cannot be read or are not as
// the game leaves them before it builds the curve: a scale of exactly 1 and a flag of 0 or 1.
bool SoftenBloom(void* bloom, float share = kPairBloom) noexcept;

// Holds the dirt strength of one bloom call at 0, and puts it back when the call is over, when the game would queue the dirt: a
// strength above 0 and a texture. Nothing otherwise, or when it cannot be read or written. The texture pointer is never touched.
class NoDirt {
public:
    explicit NoDirt(void* bloom) noexcept;
    ~NoDirt();
    NoDirt(const NoDirt&) = delete;
    NoDirt& operator=(const NoDirt&) = delete;
    bool held() const noexcept { return held_; }

private:
    void* bloom_ = nullptr;
    float strength_ = 0.0f;
    bool held_ = false;
};

}  // namespace decima::post
