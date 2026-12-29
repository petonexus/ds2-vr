// A pair of eyes is drawn without motion blur, depth of field, vignette, grain, radial blur, distortion, chromatic aberration
// and lens flares, and the game has them again as it would without the mod when no pair is drawn.
#include "decima/post_effects.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "post_effects: %s\n", why);
    std::exit(1);
}

using namespace decima::post;

constexpr std::uint32_t kFile = 0x3F96F;  // the mask as the executable holds it
constexpr std::uint32_t kPair = 0x0F904;  // without 0x1, 0x2, 0x8, 0x20, 0x40, 0x10000 and 0x20000: bloom, colour, exposure stay

// A service as the game has it: a table whose slot 0x120 is the getter, and the options at +0x808 of the object.
struct Service {
    std::array<std::uint8_t, sizeof kOptionsGetter> getter{};
    std::array<const void*, kOptionsSlot + 1> table{};
    std::vector<std::byte> object = std::vector<std::byte>(kOptionsAt + kOptionsBytes);
    void* pointer = nullptr;
    explicit Service(std::uint8_t vignette, float motion_blur = 0.02f, std::uint8_t flares = 1) {
        std::memcpy(getter.data(), kOptionsGetter, sizeof kOptionsGetter);
        table[kOptionsSlot] = getter.data();
        const void* first = table.data();
        std::memcpy(object.data(), &first, sizeof first);
        object[kOptionsAt + kVignetteOption] = std::byte{vignette};
        std::memcpy(object.data() + kOptionsAt + kMotionBlurOption, &motion_blur, sizeof motion_blur);
        object[kOptionsAt + kFlaresOption] = std::byte{flares};
        pointer = object.data();
    }
};

void Masks() {
    int first = 0, other = 0;
    Check(TraceForView(true, 1, &first, &first) == 0, "a paired view asks the shared reflection history to clear");
    Check(TraceForView(false, 1, &first, &first) == 1 && TraceForView(true, 1, nullptr, &first) == 1 &&
          TraceForView(true, 1, &first, &other) == 1 && TraceForView(true, 1, nullptr, nullptr) == 1 &&
          TraceForView(true, 0, &first, &first) == 0, "the map, a separate view and a disabled trace retain their own choice");
    Check(PairMask(kFile) == kPair, "a pair takes those seven away, and nothing else");
    Check(PairMask(kPair) == kPair, "a mask without them stays so");
    std::vector<std::byte> options(kOptionsBytes);
    options[kVignetteOption] = std::byte{1};
    const auto motion = [&options](float value) { std::memcpy(options.data() + kMotionBlurOption, &value, sizeof value); };
    motion(0.02f);
    Check(OptionsMask(kPair, options) == kFile, "the options on give everything back");
    options[kVignetteOption] = std::byte{0};
    Check(OptionsMask(kPair, options) == (kFile & ~0x40u), "vignette off, it stays away and the rest comes back");
    Check(OptionsMask(kFile, options) == (kFile & ~0x40u), "and a mask with it loses it, as the game's apply would do");
    options[kVignetteOption] = std::byte{2};
    Check(OptionsMask(0, options) == 0x3006Bu, "any value but 0 is on, as in the game");
    motion(0.01f);
    Check(OptionsMask(0, options) == (0x3006Bu & ~kMotionBlur), "motion blur at 0.01 is off");
    motion(0.0f);
    Check(OptionsMask(0, options) == (0x3006Bu & ~kMotionBlur), "motion blur at 0 is off");
    motion(0.02f);
    Check(OptionsMask(0, options) == 0x3006Bu, "motion blur above 0.01 is on");
    motion(std::numeric_limits<float>::quiet_NaN());
    Check(OptionsMask(0, options) == (0x3006Bu & ~kMotionBlur), "a NaN motion blur is not above 0.01");
    motion(0.0f);
    options[kVignetteOption] = std::byte{0};
    Check(OptionsMask(0, options) & kDepthOfField, "depth of field is on without a pair, whatever the options");
    Check(OptionsMask(0x123, std::span(options).first(8)) == 0x123u, "options that are not whole change nothing");
}

void Places() {
    std::array<std::uint8_t, 128> code{};
    const std::int32_t six = 20, seven = 30, flares_at = 7;
    std::memcpy(code.data() + 2, &six, 4);
    std::memcpy(code.data() + 3 + 8, &seven, 4);
    std::memcpy(code.data() + 50 + 9, &flares_at, 4);
    const auto sites = SitesOf(code.data(), code.data() + 8, code.data() + 50);
    Check(sites && reinterpret_cast<std::uint8_t*>(sites->mask) == code.data() + 6 + six, "the mask is after the six-byte load");
    Check(sites && reinterpret_cast<const std::uint8_t*>(sites->service) == code.data() + 8 + 7 + seven,
          "the service is after the seven-byte load");
    Check(sites && sites->flares == code.data() + 50 + 13 + flares_at, "the flares byte is after the store at match + 13");
    const auto no_flares = SitesOf(code.data(), code.data() + 8, nullptr);
    Check(no_flares && no_flares->flares == nullptr && no_flares->mask == sites->mask, "no flares store, the mask sites stay");
    Check(!SitesOf(nullptr, code.data(), code.data()) && !SitesOf(code.data(), nullptr, code.data()),
          "a missing load gives no sites");
}

void Options() {
    Service service(1);
    Check(OptionsInUse(&service.pointer) == service.object.data() + kOptionsAt, "the options are read where the getter says");
    service.getter[3] = 0x09;
    Check(!OptionsInUse(&service.pointer), "another getter is not trusted");
    void* none = nullptr;
    Check(!OptionsInUse(&none) && !OptionsInUse(nullptr), "no service, no options");
    Check(!VignetteOption(&service.pointer) && !VignetteOption(&none), "nor a vignette option");
    Check(!MotionBlurOption(&service.pointer) && !MotionBlurOption(&none), "nor a motion blur option");
    Check(!FlaresOption(&service.pointer) && !FlaresOption(&none), "nor a flares option");
    Service on(1), off(0);
    Check(VignetteOption(&on.pointer) == true && VignetteOption(&off.pointer) == false, "which is read from the options in use");
    Check(MotionBlurOption(&on.pointer) == true, "motion blur is on above 0.01");
    Service edge(1, 0.01f), still(1, 0.0f), nan_blur(1, std::numeric_limits<float>::quiet_NaN());
    Check(MotionBlurOption(&edge.pointer) == false && MotionBlurOption(&still.pointer) == false &&
              MotionBlurOption(&nan_blur.pointer) == false,
          "motion blur is off at 0.01, at 0 and at a NaN");
    Service flares_on(1, 0.02f, 1), flares_off(1, 0.02f, 0), flares_five(1, 0.02f, 5);
    Check(FlaresOption(&flares_on.pointer) == std::uint8_t{1} && FlaresOption(&flares_off.pointer) == std::uint8_t{0} &&
              FlaresOption(&flares_five.pointer) == std::uint8_t{5},
          "the flares byte is the options byte as it is");
    std::uint32_t mask = kFile;
    Check(ReadMask({&mask, nullptr, nullptr}) == kFile && !ReadMask({nullptr, nullptr, nullptr}), "the mask is read where it is");
    std::uint8_t flares = 5;
    Check(ReadFlares({nullptr, nullptr, &flares}) == std::uint8_t{5} && !ReadFlares({nullptr, nullptr, nullptr}),
          "the flares byte is read where it is");
}

void Holding() {
    Service on(1);
    std::uint32_t mask = kFile;
    std::uint8_t flares = 1;
    Flat flat;
    const Sites sites{&mask, &on.pointer, &flares};
    Check(Hold(sites, true, flat) == kPair && mask == kPair && flares == 0, "a pair is drawn without those effects");
    Check(Hold(sites, true, flat) == kPair && mask == kPair && flares == 0, "and stays so frame after frame");
    Check(Hold(sites, false, flat) == kFile && mask == kFile && flares == 1 && mask & kDepthOfField,
          "without a pair the options give them back, depth of field too");
    Service off(0, 0.02f, 0);
    Check(Hold({&mask, &off.pointer, &flares}, false, flat) == (kFile & ~0x40u) && mask == (kFile & ~0x40u) &&
              flat.bits == (kOffInPair & ~0x40u) && flat.flares == 0 && flares == 0,
          "options off are kept off, and remembered");
    Check(Hold(sites, true, flat) == kPair && mask == kPair && flares == 0, "a pair again");
    off.getter[0] = 0;
    Check(Hold({&mask, &off.pointer, &flares}, false, flat) == (kFile & ~0x40u) && mask == (kFile & ~0x40u) && flares == 0,
          "options that cannot be read give back what was there before the pair");
    mask = kFile ^ 0x4u;
    Check(Hold(sites, true, flat) == (kPair ^ 0x4u) && mask == (kPair ^ 0x4u), "bloom off stays off in a pair");
    Check(Hold(sites, false, flat) == (kFile ^ 0x4u) && mask == (kFile ^ 0x4u) && flares == 1,
          "and after: no other bit is written");
    Check(!Hold({nullptr, &on.pointer, &flares}, true, flat), "nothing without a mask");

    // Motion blur as the options say, and the flares byte copied as it is, then remembered.
    Service mb_on(1, 0.02f, 5), mb_edge(1, 0.01f, 5), mb_off(1, 0.0f, 1);
    mask = kFile;
    flares = 1;
    Flat remembered;
    Check(Hold({&mask, &mb_off.pointer, &flares}, false, remembered) == (kFile & ~kMotionBlur) && mask == (kFile & ~kMotionBlur) &&
              remembered.bits == (kOffInPair & ~kMotionBlur),
          "motion blur off at 0, and remembered");
    Check(Hold({&mask, &mb_on.pointer, &flares}, false, remembered) == kFile && mask == kFile && flares == 5 && remembered.flares == 5,
          "motion blur on at 0.02, flares the options byte as it is");
    Check(Hold({&mask, &mb_edge.pointer, &flares}, false, remembered) == (kFile & ~kMotionBlur) && flares == 5,
          "motion blur off at 0.01");
    Check(Hold({&mask, &mb_on.pointer, &flares}, true, remembered) == kPair && flares == 0, "a pair takes flares away too");
    mb_on.getter[0] = 0;
    Check(Hold({&mask, &mb_on.pointer, &flares}, false, remembered) == (kFile & ~kMotionBlur) && flares == 5,
          "options that cannot be read give back the remembered flares byte");

    // No flares byte found: the mask is still held.
    mask = kFile;
    Flat no_flares;
    Check(Hold({&mask, &on.pointer, nullptr}, true, no_flares) == kPair && mask == kPair, "no flares byte, a pair still holds the mask");
    Check(Hold({&mask, &on.pointer, nullptr}, false, no_flares) == kFile && mask == kFile, "and no flares byte by itself");
    auto* unreadable = reinterpret_cast<std::uint8_t*>(std::uintptr_t{0x10});
    Check(Hold({&mask, &on.pointer, unreadable}, true, no_flares) == kPair && mask == kPair, "a flares byte that cannot be read leaves the mask held");
}

void Dirt() {
    std::array<std::byte, 0x300> bloom{};
    std::array<std::byte, 8> texture{};
    for (std::size_t i = 0; i < texture.size(); ++i) texture[i] = static_cast<std::byte>(0xA0 + i);
    std::memcpy(bloom.data() + 0x278, texture.data(), texture.size());
    const auto strength = [&bloom] { float value = 0; std::memcpy(&value, bloom.data() + kDirtStrengthAt, sizeof value); return value; };
    const auto set = [&bloom](float value) { std::memcpy(bloom.data() + kDirtStrengthAt, &value, sizeof value); };
    set(0.5f);
    {
        NoDirt dirt(bloom.data());
        Check(dirt.held(), "dirt strength above 0 is held");
        Check(strength() == 0.0f, "inside the scope the dirt strength is 0");
        Check(std::memcmp(bloom.data() + 0x278, texture.data(), texture.size()) == 0, "the dirt texture pointer is not touched inside");
    }
    Check(strength() == 0.5f, "after the scope the dirt strength is 0.5f again");
    set(0.0f);
    {
        NoDirt dirt(bloom.data());
        Check(!dirt.held() && strength() == 0.0f, "at 0 nothing is written and held() is false");
    }
    set(-0.5f);
    {
        NoDirt dirt(bloom.data());
        Check(!dirt.held() && strength() == -0.5f, "below 0 nothing is written and held() is false");
    }
    {
        NoDirt dirt(nullptr);
        Check(!dirt.held(), "a null bloom writes nothing and held() is false");
    }
    Check(std::memcmp(bloom.data() + 0x278, texture.data(), texture.size()) == 0, "bytes 0x278..0x27F never change");
    std::memset(bloom.data() + 0x278, 0, 8);
    set(0.5f);
    {
        NoDirt dirt(bloom.data());
        Check(!dirt.held() && strength() == 0.5f, "without a dirt texture the game queues no dirt: nothing is held or counted");
    }
}

void Haze() {
    std::array<std::byte, 0x300> bloom{};
    const auto set = [&bloom](float scale, int wanted) {
        bloom.fill(std::byte{0xCD});
        std::memcpy(bloom.data() + kCurveScaleAt, &scale, sizeof scale);
        bloom[kCurveWantedAt] = static_cast<std::byte>(wanted);
    };
    const auto scale = [&bloom] { float value = 0; std::memcpy(&value, bloom.data() + kCurveScaleAt, sizeof value); return value; };
    const auto wanted = [&bloom] { return std::to_integer<int>(bloom[kCurveWantedAt]); };
    Check(kPairBloom > 0 && kPairBloom < 0.25f, "a pair has less bloom than the quarter that still left a haze, not none");
    for (const int flag : {0, 1}) {
        set(1.0f, flag);
        const auto before = bloom;
        Check(SoftenBloom(bloom.data()) && scale() == kPairBloom, "a pair's curve is built with the weaker scale");
        Check(wanted() == 1, "and the game is asked for that curve even when nothing else changed it");
        for (std::size_t i = 0; i < bloom.size(); ++i)
            Check(i == kCurveWantedAt || (i >= kCurveScaleAt && i < kCurveScaleAt + 4) || bloom[i] == before[i], "nothing else is written");
    }
    // The game puts the scale back to 1 before every curve. Anything else is not what was read in the executable: hands off.
    for (const float other : {0.0f, kPairBloom, 0.99f, 2.0f, std::numeric_limits<float>::quiet_NaN()}) {
        set(other, 1);
        const auto before = bloom;
        Check(!SoftenBloom(bloom.data()) && bloom == before, "a scale that is not the game's 1 is left alone");
    }
    set(1.0f, 7);
    auto before = bloom;
    Check(!SoftenBloom(bloom.data()) && bloom == before, "a flag that is neither 0 nor 1 is left alone");
    set(1.0f, 1);
    before = bloom;
    Check(!SoftenBloom(bloom.data(), -0.1f) && !SoftenBloom(bloom.data(), 1.1f) && bloom == before, "only a share from 0 to 1 is written");
    Check(!SoftenBloom(nullptr) && !SoftenBloom(reinterpret_cast<void*>(std::uintptr_t{0x10})), "no settings, nothing is written");
}

}  // namespace

int main() {
    Masks();
    Places();
    Options();
    Holding();
    Dirt();
    Haze();
    std::puts("post_effects: all passed");
}
