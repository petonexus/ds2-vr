#include "decima/tile_view.h"
#include "decima/sun_shadows.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace {
using namespace decima::tiles;
using Rect = std::array<std::int32_t, 4>;
constexpr std::int32_t kNone = -7;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "tile view: %s\n", why);
    std::exit(1);
}

template <class T>
T Get(const void* base, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(base) + offset, sizeof value);
    return value;
}
void Put(void* base, std::size_t offset, const auto& value) {
    std::memcpy(static_cast<std::byte*>(base) + offset, &value, sizeof value);
}

// A view's record, and one of the contexts that the game makes from it.
struct View {
    std::vector<std::byte> record = std::vector<std::byte>(0xA60), context = std::vector<std::byte>(0x12D0);

    View(Rect whole, float left, float right, std::int32_t index, Rect picture) {
        Put(record.data(), 0x200, whole);
        Put(record.data(), 0x70, left);
        Put(record.data(), 0x74, right);
        Put(record.data(), 0x89C, index);
        Put(context.data(), 0x200, picture);
        Put(context.data(), 0x2E0, Rect{kNone, kNone, kNone, kNone});
    }
    Rect Drawn() {
        HoldToTile(context.data(), record.data());
        return Get<Rect>(context.data(), 0x2E0);
    }
};

namespace sun = decima::sun;
using SunMatrix = std::array<float, 16>;
constexpr SunMatrix kCascade{.04f, .03f, 0, 0, -.03f, .04f, 0, 0, 0, 0, .004f, 0, -.2f, .3f, .02f, 1};
constexpr SunMatrix kTexture{.5f, 0, 0, 0, 0, -.5f, 0, 0, 0, 0, 1, 0, .5f, .5f, 0, 1};

struct SunJob {
    std::array<std::byte, 0xCB0> cache{};
    decima::EyeRecord original{};
    decima::EyeRecords eyes{};
    std::vector<std::byte> job = std::vector<std::byte>(0x41A0);

    std::byte* Receiver(int eye) { return job.data() + 0x7E0 + eye * 0x1240; }
    std::byte* Texture(int eye) { return job.data() + 0x570 + eye * 0x1240; }
    std::byte* Samples(int eye) { return job.data() + 0x25C0 + eye * 0xDF0; }
    bool Correct(int eye, sun::Input& out) { return sun::ForEye(Samples(eye), Texture(eye), Receiver(eye), out); }

    SunJob() {
        auto* centre = original.bytes.data();
        Put(centre, 0, 157u);
        Put(centre, 0x20, std::array<double, 3>{2000., 300., 100.});
        // Turned 90 degrees. Eye separation is now on world Y, not world X.
        Put(centre, 0x38, std::array<float, 9>{0, 1, 0, -1, 0, 0, 0, 0, 1});
        Put(centre, 0x60, std::array<float, 6>{.2f, 10000, .2f, -.2f, -.2f, .2f});
        Put(centre, 0x200, Rect{0, 0, 3440, 1440});
        Put(centre, 0x898, 1);
        Put(centre, 0x988, cache.data());
        Put(cache.data(), 0, std::array<int, 3>{1, 1, 1});
        for (int i = 0; i < 2; ++i) {
            SunMatrix m = kCascade;
            for (int j = 0; j < 12; ++j) m[j] /= static_cast<float>(i + 1);
            Put(cache.data(), 0x800 + i * 64, m);
        }
        eyes.flags = 1;
        Put(job.data(), 0, 2);
        for (int i = 0; i < 2; ++i) {
            auto& record = eyes.records[i];
            record = original;
            Put(record.bytes.data(), 0x28, 300. + (i ? -.0315 : .0315));
            Put(record.bytes.data(), 0x70, i ? -.2f : -.6f);
            Put(record.bytes.data(), 0x200, Rect{0, 0, i ? 1720 : 3440, 1440});
            Put(record.bytes.data(), 0x89C, i);
            Put(job.data(), 0x2548 + 8 * i, Samples(i));
            Put(Receiver(i), 0, record);
            Put(Receiver(i), 0x898, 4);  // the lighting job replaces the view flag by a draw mask
            Put(Texture(i), 0, kTexture);
            std::memset(Samples(i), 0xA5, sizeof(sun::Input));
            std::memcpy(Samples(i), cache.data() + 0x800, 128);
            Put(Samples(i), 0x430, std::array<int, 2>{1, 1});
        }
    }
};

void SunSelectionSeesBothEyes() {
    // Captured centre at pitch -10.05 degrees and near 20 cm, narrower than both eyes.
    // Pitch up by 25 degrees. A ground point 10 degrees below the horizon stays in both eyes.
    std::vector<std::byte> owner(0xA410 + 0xCB0);
    auto* record = owner.data();
    auto* lens = record + 0x20;
    auto* cache = record + 0xA410;
    Put(record, 0, 157u);
    Put(record, 0x898, 1);
    Put(record, 0x988, cache);
    Put(lens, 0x18, std::array{1.f, 0.f, 0.f});
    Put(lens, 0x24, std::array{0.f, .96592583f, .25881905f});
    Put(lens, 0x30, std::array{0.f, -.25881905f, .96592583f});
    Put(lens, 0x40, std::array{.2f, 10000.f, .06749999f, -.06749999f, -.12f, .12f});
    const auto centre = decima::ReadProducedCamera(record)->camera.frustum;
    const std::array fields{core::Frustum{-1.45f, 1.01f, -1.48f, 1.4f}, core::Frustum{-1.01f, 1.45f, -1.42f, 1.49f}};
    const auto reference = owner;
    decima::EyeRecord copy{};
    const auto select = [&] { return sun::Select(record, lens, cache, copy); };
    sun::Reset();
    Check(!select(), "no sun selection before a tracked head");
    sun::Track(record, centre, fields);
    const auto* widened = select();
    const float ground = -std::tan(25.f * .01745329252f) * centre.near_plane;
    Check(ground < centre.bottom && widened && ground > Get<float>(widened, 0x4C),
          "sun selection must keep an eye-visible receiver after a pitch up");
    Check(widened == copy.bytes.data() + 0x20 && owner == reference, "sun selection uses a private copy");
    auto expected = Get<decima::EyeRecord>(record, 0);
    Put(expected.bytes.data(), 0x68, centre.near_plane * fields[1].up);
    Put(expected.bytes.data(), 0x6C, centre.near_plane * fields[0].down);
    Put(expected.bytes.data(), 0x70, centre.near_plane * fields[0].left);
    Put(expected.bytes.data(), 0x74, centre.near_plane * fields[1].right);
    Check(copy.bytes == expected.bytes, "only the four extents change, covering both asymmetric eyes after yaw and pitch");
    sun::Track(record, centre, fields, .063f);
    Put(expected.bytes.data(), 0x70, centre.near_plane * fields[0].left - .0315f);
    Put(expected.bytes.data(), 0x74, centre.near_plane * fields[1].right + .0315f);
    Check(select() && copy.bytes == expected.bytes && owner == reference, "shadow coverage follows the outer eye origins");
    sun::Track(record, centre, fields, .2f);
    Check(!select(), "an invalid eye separation revokes the selection");
    sun::Track(record, centre, fields, .063f);
    Check(!sun::Select(record, lens + 4, cache, copy) && !sun::Select(record, lens, cache + 16, copy),
          "no substitution in the other sun builder path");
    Put(record, 0x89C, 1);
    Check(!select(), "no sun substitution for a second camera");
    Put(record, 0x89C, 0);
    Put(record, 0x898, 4);
    Check(!select(), "no sun substitution for a lighting copy");
    Put(record, 0x898, 1);
    Put(record, 0x988, cache + 1);
    Check(!select(), "the receiving cache must be owned by this exact record");
    Put(record, 0x988, cache);
    Put(record, 0, 158u);
    Check(!select(), "a subsequent frame cannot reuse the previous aperture");
    Put(record, 0, 157u);
    Put(lens, 0x48, .07f);
    Check(!select(), "a different camera does not inherit the previous aperture");
    Put(lens, 0x48, centre.top);
    auto broken = centre;
    broken.far_plane = std::numeric_limits<float>::infinity();
    Put(lens, 0x44, broken.far_plane);
    sun::Track(record, broken, fields);
    Check(!select(), "the eye builder refused this depth range");
    Put(lens, 0x44, centre.far_plane);
    broken = centre;
    broken.axis_up[1] = std::numeric_limits<float>::infinity();
    Put(lens, 0x30, broken.axis_up);
    sun::Track(record, broken, fields);
    Check(!select(), "a non-finite view axis cannot authorize a shared shadow");
    Put(lens, 0x30, centre.axis_up);
    auto bad = fields;
    bad[0].down = std::numeric_limits<float>::quiet_NaN();
    sun::Track(record, centre, bad);
    Check(!select(), "one invalid eye clears the previous selection");
    bad = fields;
    bad[1].left = std::numeric_limits<float>::infinity();
    sun::Track(record, centre, bad);
    Check(!select(), "a corrupt lens cannot take part in shared sun selection");
    const core::Frustum side{-1, 1, -.27f, .28f};
    sun::Track(record, centre, {side, side});
    const auto* horizontal = select();
    Check(horizontal && Get<float>(horizontal, 0x48) == centre.top && Get<float>(horizontal, 0x4C) == centre.bottom &&
          Get<float>(horizontal, 0x50) == -.2f && Get<float>(horizontal, 0x54) == .2f,
          "a receiver 40 degrees from centre is still visible after turning sideways with a shallow lens");
    const core::Frustum flat{-.5f, .5f, -.27f, .28f};
    sun::Track(record, centre, {flat, flat});
    Check(!select(), "never narrow a wider native view");
    sun::Track(record, centre, fields);
    sun::Reset();
    Check(!select(), "the next session starts without a pending selection");
}

void OnlySharedCameraShadowsMove() {
    SunJob frame;
    sun::Input copy{};
    sun::Reset();
    Check(!frame.Correct(0, copy), "no assumption about a centre before a recorded source");
    sun::Observe(frame.original, frame.eyes);
    const auto untouched = frame.job;
    const auto cache = frame.cache;
    for (int i = 0; i < 2; ++i) {
        Check(frame.Correct(i, copy), "use the two actual eye origins for shared camera-relative sun cascades");
        auto expected = Get<sun::Input>(frame.Samples(i), 0);
        for (int j = 0; j < 2; ++j) {
            const auto at = j * sizeof(SunMatrix);
            auto m = Get<SunMatrix>(frame.Samples(i), at);
            const auto fixed = Get<SunMatrix>(copy.bytes.data(), at);
            for (int k = 0; k < 3; ++k) {
                const float world = m[12 + k] + .85f * m[k];
                const float local = fixed[12 + k] + (.85f - (i ? -.0315f : .0315f)) * fixed[k];
                Check(std::abs(world - local) < 1.e-6f, "the same road point must hit the same sun texel from either eye");
                m[12 + k] = fixed[12 + k];
            }
            Put(expected.bytes.data(), at, m);
        }
        Check(copy.bytes == expected.bytes, "only the active cascades' translation may change");
    }
    Check(frame.job == untouched && frame.cache == cache, "the source, atlas and other view are untouched");
    sun::Input left, right;
    Check(sun::ForEye(frame.Samples(1), frame.Texture(1), frame.Receiver(1), left),
          "the second record is the left eye even when lighting runs it first");
    Check(sun::ForEye(frame.Samples(0), frame.Texture(0), frame.Receiver(0), right),
          "the first record is the right eye even when lighting runs it last");
    Check(Get<float>(right.bytes.data(), 0x30) > kCascade[12] && Get<float>(left.bytes.data(), 0x30) < kCascade[12] &&
          frame.job == untouched && frame.cache == cache, "opposite camera offsets, including the reverse submission order");
    Check(!sun::ForEye(frame.Samples(0), frame.Texture(0), frame.Receiver(1), copy), "foreign receiver");
    Check(!sun::ForEye(frame.Samples(0), frame.Texture(1), frame.Receiver(0), copy), "another view's binding");
    const auto reject = [&](std::byte* at, std::size_t offset, auto value) {
        const auto saved = Get<decltype(value)>(at, offset);
        Put(at, offset, value);
        copy.bytes.fill(std::byte{0xEC});
        const auto prior = copy.bytes;
        for (int eye = 0; eye < 2; ++eye) {
            Check(!frame.Correct(eye, copy), "any bad member rejects both samples");
            Check(copy.bytes == prior, "a rejected shadow job must not publish partial or other-eye samples");
        }
        Put(at, offset, saved);
    };
    reject(frame.job.data(), 0, 1);
    reject(frame.job.data(), 0x2550, frame.Samples(0));
    reject(frame.Receiver(1), 0x988, std::uintptr_t{0});
    reject(frame.Receiver(0), 0x898, 1);
    reject(frame.Receiver(1), 0x898, 8);
    reject(frame.Receiver(0), 0x89C, 1);
    reject(frame.Receiver(0), 0, 158u);
    reject(frame.Receiver(1), 0x28, 300.);
    reject(frame.Texture(1), 0, 1.f);
    reject(frame.Samples(0), 0x430, 7);
    reject(frame.Samples(1), 0x30, .9f);
    Put(frame.Samples(0), 0x30, .8f);
    Put(frame.Samples(1), 0x30, .8f);
    Check(!frame.Correct(1, copy), "a translation-only change is not proof of a new basis");
    frame.job = untouched;
    auto current = kCascade;
    current[0] = current[5] = .03f;
    current[1] = .04f;
    current[4] = -.04f;
    current[12] = .17f;
    for (int i = 0; i < 2; ++i) {
        Put(frame.Samples(i), 0, current);
        Put(frame.Samples(i), 64, current);
    }
    Check(frame.Correct(1, copy) && std::abs(Get<float>(copy.bytes.data(), 0x30) - (.17f - .0315f * .03f)) < 1.e-6f &&
          frame.Correct(0, copy) && std::abs(Get<float>(copy.bytes.data(), 0x70) - (.17f + .0315f * .03f)) < 1.e-6f,
          "an exactly shared, rebuilt light basis uses the live cascades in both eyes");
    reject(frame.Samples(1), 0x30, .1701f);
    reject(frame.Receiver(1), 0, 158u);
    frame.job = untouched;
    sun::Reset();
    Check(!frame.Correct(1, copy), "a stopped pair leaves no matching sample");
    Put(frame.original.bytes.data(), 0x28, 300.015);
    sun::Observe(frame.original, frame.eyes);
    Check(!frame.Correct(1, copy), "do not assume an origin halfway between the eyes");
    Put(frame.original.bytes.data(), 0x28, 300.);
    Put(frame.cache.data(), 0x83C, 0.f);
    for (int i = 0; i < 2; ++i) Put(frame.Samples(i), 0x3C, 0.f);
    sun::Observe(frame.original, frame.eyes);
    Check(!frame.Correct(0, copy), "a non-affine transform cannot take a camera translation");
    auto invalid = kCascade;
    invalid[0] = (std::numeric_limits<float>::max)();
    invalid[1] = invalid[4] = 0;
    invalid[12] = -invalid[0];
    Put(frame.cache.data(), 0x800, invalid);
    for (int i = 0; i < 2; ++i) Put(frame.Samples(i), 0, invalid);
    sun::Observe(frame.original, frame.eyes);
    Check(!frame.Correct(0, copy) && !frame.Correct(1, copy), "one eye would overflow so reject both");
    invalid = kCascade;
    invalid[12] = invalid[13] = 1.e20f;
    Put(frame.cache.data(), 0x800, invalid);
    for (int i = 0; i < 2; ++i) Put(frame.Samples(i), 0, invalid);
    sun::Observe(frame.original, frame.eyes);
    Check(!frame.Correct(1, copy) && !frame.Correct(0, copy), "a translation lost to rounding must not count as applied");
    sun::Reset();
}

void FirstEyeDrawsInItsTile() {
    const Rect whole{0, 0, 3440, 1440};
    Check(View(whole, -3.31f, 1.38f, 0, whole).Drawn() == Rect{1720, 0, 3440, 1440}, "at full size, the right half");
    Check(View(whole, -3.31f, 1.38f, 0, {0, 0, 1720, 720}).Drawn() == Rect{860, 0, 1720, 720}, "in the half-size picture too");
    Check(View(whole, -3.31f, 1.38f, 0, {0, 0, 491, 205}).Drawn() == Rect{245, 0, 491, 205}, "and where the half is not whole");
    Check(View({17, 40, 1321, 810}, -3.f, 1.f, 0, {17, 40, 1321, 810}).Drawn() == Rect{665, 40, 1321, 810},
          "the tile starts where the records split the target, not in the middle");
    View view(whole, -3.31f, 1.38f, 0, whole);
    const auto before = view.context;
    view.Drawn();
    Put(view.context.data(), 0x2E0, Rect{kNone, kNone, kNone, kNone});
    Check(view.context == before, "nothing else in the context changes");
}

void BloomUsesOnlyItsOwnPixels() {
    using decima::EyeRecord;
    const Rect area{0, 0, 1840, 1040};
    View view(area, -.15f, .05f, 0, area);
    Put(view.record.data(), 0x2E0, area);
    Put(view.record.data(), 0x210, area);
    const auto original = view.record;
    EyeRecord copy, twice;
    Check(RightBloom(view.record.data(), copy), "the bloom pass can use the right eye alone");
    const Rect tile{918, 0, 1840, 1040};
    Check(Get<Rect>(copy.bytes.data(), 0x200) == tile && Get<Rect>(copy.bytes.data(), 0x210) == tile &&
          Get<Rect>(copy.bytes.data(), 0x2E0) == tile, "two pixels before the seam in both the current and previous rectangles");
    Check(view.record == original && !RightBloom(copy.bytes.data(), twice), "the view stays whole and a tile is never split again");
    const auto before = copy.bytes;
    Check(CaptureTile(copy.bytes.data(), twice) && copy.bytes == before, "the capture reads a private tile");
    Check(Get<Rect>(twice.bytes.data(), 0x200) == Rect{920, 0, 1840, 1040}, "capture begins at the true seam");
    Put(twice.bytes.data(), 0x200, tile);
    Check(twice.bytes == before, "capture changes only the input rectangle");
    Put(twice.bytes.data(), 0x210, area);
    Check(!CaptureTile(twice.bytes.data(), copy), "a partial match cannot select another pass");
    Check(!CaptureTile(nullptr, copy) && !CaptureTile(copy.bytes.data(), copy), "no missing or aliased bloom source");
    copy.bytes = before;
    Put(copy.bytes.data(), 0x200, area);
    Put(copy.bytes.data(), 0x2E0, area);
    Put(copy.bytes.data(), 0x210, area);
    Check(!std::memcmp(view.record.data(), copy.bytes.data(), copy.bytes.size()), "all other fields are copied exactly");
    Put(view.record.data(), 0x210, Rect{0, 0, 2000, 1000});
    Check(RightBloom(view.record.data(), copy) && Get<Rect>(copy.bytes.data(), 0x200) == tile &&
          Get<Rect>(copy.bytes.data(), 0x210) == Rect{998, 0, 2000, 1000}, "a frame before of another size has its seam elsewhere");
    Check(CaptureTile(copy.bytes.data(), twice) && Get<Rect>(twice.bytes.data(), 0x200) == Rect{920, 0, 1840, 1040}, "and the capture goes on");
    for (const Rect stale : {Rect{}, Rect{8, 0, 1840, 1040}, Rect{0, 8, 1840, 1040}}) {
        Put(view.record.data(), 0x210, stale);
        Check(!RightBloom(view.record.data(), copy), "ignore a previous viewport that is none of the pair's");
    }
    Put(view.record.data(), 0x210, area);
    Put(view.record.data(), 0x89C, 1);
    Check(!RightBloom(view.record.data(), copy), "the left eye already starts at zero");
    Put(view.record.data(), 0x89C, 0);
    Put(view.record.data(), 0x70, -.05f);
    Check(!RightBloom(view.record.data(), copy) && !RightBloom(nullptr, copy), "regular and missing views pass through");
    const Rect odd{0, 0, 3424 + 8, 1440};
    View uneven(odd, -.15f, .05f, 0, odd);
    Put(uneven.record.data(), 0x210, odd);
    Check(RightBloom(uneven.record.data(), copy) && Get<int>(copy.bytes.data(), 0x200) == 1710,
          "the seam follows the two native tiles split at eight-pixel blocks");
}

void UploadRejectsBeforeCopying() {
    ViewBlock source{}, copy{};
    copy.bytes.fill(std::byte{0xA5});
    const auto empty = copy.bytes;
    Put(source.bytes.data(), 0x35C, 1u);
    Check(!CorrectEyeUpload(source.bytes.data(), copy) && copy.bytes == empty,
          "an orthographic upload must not populate the private block");
    Check(!CorrectEyeUpload(nullptr, copy) && !CorrectEyeUpload(copy.bytes.data(), copy) && copy.bytes == empty,
          "a missing or aliased upload is refused");

    Put(source.bytes.data(), 0x35C, 0u);
    ResetEyeRays();
    Check(!CorrectEyeUpload(source.bytes.data(), copy) && copy.bytes == empty,
          "before an eye matches, skip the full perspective upload");
    OcclusionBlock occlusion{}, scratch{};
    scratch.bytes.fill(std::byte{0xA5});
    const auto unused = scratch.bytes;
    Check(!MatchOcclusion(occlusion.bytes.data(), scratch) && scratch.bytes == unused,
          "a different shader of this size needs no full copy");

    // The flag can be readable even when the end of the block is not.
    auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 8192, MEM_RESERVE, PAGE_NOACCESS));
    Check(pages && VirtualAlloc(pages, 4096, MEM_COMMIT, PAGE_READWRITE), "the test's own upload pages");
    Check(!CorrectEyeUpload(pages + 4096, copy), "an unreadable flag is refused");
    Check(!MatchOcclusion(pages + 4096, scratch), "reject an unreadable shader");
    const Rect area{0, 0, 1840, 1032};
    View view(area, -.15f, .05f, 0, area);
    Check(!HoldToTile(pages + 4096, view.record.data()) && !HoldToTile(view.context.data(), pages + 4096),
          "an unreadable context or record is not a tile");
    Check(!NoteEyeRays(pages + 4096, view.record.data()) && !NoteEyeRays(view.context.data(), pages + 4096),
          "an unreadable context or record cannot supply a ray");
    Check(!CorrectEyeUpload(pages + 4096 - 0x400, copy), "a missing tail cannot become an upload");
    VirtualFree(pages, 0, MEM_RELEASE);
}

void OtherViewsDrawEverywhere() {
    const Rect whole{0, 0, 3440, 1440}, none{kNone, kNone, kNone, kNone};
    Check(View(whole, -0.99f, 0.99f, 0, whole).Drawn() == none, "the game's own view, with no eyes");
    Check(View({0, 0, 1720, 1440}, -1.38f, 0.97f, 1, {0, 0, 1720, 1440}).Drawn() == none, "the second eye");
    Check(View(whole, -3.31f, 1.38f, 0, {0, 0, 0, 0}).Drawn() == none, "a context without a picture");
    View view(whole, -3.31f, 1.38f, 0, whole);
    Check(!HoldToTile(view.context.data(), nullptr) && !HoldToTile(nullptr, view.record.data()), "refuse what cannot be read");
}

// The executable's own data, with nothing but the pages that are asked for.
void FogOfTheGame() {
    auto* game = static_cast<std::byte*>(VirtualAlloc(nullptr, 0xA1A3000, MEM_RESERVE, PAGE_READWRITE));
    for (const std::size_t at : {0x6F36000, 0xA1A1000}) Check(VirtualAlloc(game + at, 0x1000, MEM_COMMIT, PAGE_READWRITE), "a page of data");
    std::array<std::byte, 0x100> world{}, renderer{};
    int implementation = 0;
    Put(world.data(), 0xA8, static_cast<const void*>(renderer.data()));
    Put(renderer.data(), 0x10, static_cast<const void*>(&implementation));
    Put(game, 0x6F366C0, static_cast<const void*>(world.data()));
    Check(!Fog(game), "no fog while both switches are off");
    Put(game, 0xA1A1E50, std::uint8_t{1});
    Check(!Fog(game), "nor with one of them");
    Put(game, 0xA1A1F48, std::uint8_t{1});
    Check(Fog(game) == reinterpret_cast<std::byte*>(&implementation) + 0x119A0, "the fog inside the renderer");
    Put(renderer.data(), 0x10, static_cast<const void*>(nullptr));
    Check(!Fog(game) && !Fog(nullptr), "a missing link means no fog");
    VirtualFree(game, 0, MEM_RELEASE);

    const Rect whole{0, 0, 3440, 1440};
    View first(whole, 0, 0, 0, whole), second(whole, 0, 0, 1, whole);
    Check(!IsSecondEye(first.record.data()) && IsSecondEye(second.record.data()) && !IsSecondEye(nullptr), "which eye it is for");
    Check(IsFirstEye(first.record.data()) && !IsFirstEye(second.record.data()) && !IsFirstEye(nullptr), "and which is the first");
}

void RayOfTheVisibleHalf() {
    using Vec = std::array<float, 4>;
    const Rect area{0, 0, 1840, 1032};
    for (float jitter : {0.f, 0.0004f, -0.0004f}) {
        View view(area, -0.15f, 0.05f, 0, area);
        auto* block = view.context.data() + 0xC00;
        std::array<float, 16> projection{};
        projection[0] = 0.5f;
        projection[5] = 1;
        projection[8] = -0.5f + jitter;
        projection[11] = -1;
        Put(block, 0x40, projection);
        Put(block, 0x2C0, Vec{0, 0, 1840, 1032});
        Put(block, 0x380, Vec{4.f / 1840, -2.f / 1032, -4.f + 4 * jitter, 1});
        Put(view.record.data(), 0x4B0, Vec{0.5f, 0, 0, 0});
        const auto before = view.context;
        Put(block, 0x35C, 1u);
        Check(!NoteEyeRays(view.context.data(), view.record.data()), "orthogonal passes retain their coefficients");
        Put(block, 0x35C, 0u);
        Check(NoteEyeRays(view.context.data(), view.record.data()), "the right view sees its own centre ray");
        ViewBlock copy, again;
        Check(CorrectEyeUpload(block, copy) && view.context == before, "an exact deferred rebuild gets a private copy");
        const auto ray = Get<Vec>(copy.bytes.data(), 0x380);
        Check(std::abs(1380 * ray[0] + ray[2] - 4 * jitter) < 0.00001f, "the centre stays on axis with only the native jitter");
        Check(!CorrectEyeUpload(copy.bytes.data(), again), "a corrected block cannot be changed a second time");
        Put(copy.bytes.data(), 0x388, -4.f + 4 * jitter);
        Check(!std::memcmp(copy.bytes.data(), block, copy.bytes.size()), "no other view constants were touched");
        Put(block, 0, 1.f);
        const auto unchanged = copy.bytes;
        Check(!CorrectEyeUpload(block, copy) && copy.bytes == unchanged,
              "another camera cannot borrow that projection or cause a full upload copy");
        Put(block, 0, 0.f);
        if (jitter == 0) {
            auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 8192, MEM_RESERVE, PAGE_NOACCESS));
            Check(pages && VirtualAlloc(pages, 4096, MEM_COMMIT, PAGE_READWRITE), "the test's partial constant buffers");
            auto* partial = pages + 4096 - 0x400;
            std::memcpy(partial, block, 0x400);
            Check(!CorrectEyeUpload(partial, again), "the matching view still needs a readable tail");
            VirtualFree(pages, 0, MEM_RELEASE);
        }
        Put(view.record.data(), 0x89C, 2);
        Check(!NoteEyeRays(view.context.data(), view.record.data()), "no changes to other views");
    }
}

OcclusionBlock Occlusion(float width, float height, float tx, float ty, float divisor = 1) {
    OcclusionBlock result{};
    const float sx = width / 3072, sy = height / 1728;
    const float x = 2 * tx / sx, y = -2 * ty / sy;
    const std::array<float, 14> head{sx, sy, 1.f / 3072, 1.f / 1728, -.05f, -.000005f,
                                     tx, ty, x, y, -tx, ty, divisor * x / width, divisor * y / height};
    Put(result.bytes.data(), 0, head);
    return result;
}

void OcclusionSeesTheVisibleHalf() {
    ResetEyeRays();
    OcclusionBlock copy, again;
    const auto original = Occlusion(1840, 1032, 2, 1);
    copy.bytes.fill(std::byte{0xA5});
    const auto unused = copy.bytes;
    Check(!MatchOcclusion(original.bytes.data(), copy) && copy.bytes == unused,
          "no ambient copy before a matching eye");
    RayOfTheVisibleHalf();  // leaves the three jittered right-eye records
    auto* pages = static_cast<std::byte*>(VirtualAlloc(nullptr, 8192, MEM_RESERVE, PAGE_NOACCESS));
    Check(pages && VirtualAlloc(pages, 4096, MEM_COMMIT, PAGE_READWRITE), "the test's partial ambient buffer");
    auto* partial = pages + 4096 - 64;
    std::memcpy(partial, original.bytes.data(), 64);
    Check(!MatchOcclusion(partial, copy), "a matching ambient header still needs a readable tail");
    VirtualFree(pages, 0, MEM_RELEASE);
    for (const float divisor : {1.f, 2.f}) {
        auto block = Occlusion(1840, 1032, 2, 1, divisor);
        auto expected = block;
        Put(expected.bytes.data(), 0x28, -3.f);
        Check(MatchOcclusion(block.bytes.data(), copy) && copy.bytes == expected.bytes,
              "the ambient ray of the right eye starts at -3 and its visible centre faces ahead");
        Check(!MatchOcclusion(copy.bytes.data(), again), "never shift two times");
        Check(block.bytes == Occlusion(1840, 1032, 2, 1, divisor).bytes, "leave the source intact");
    }
    for (auto mismatch : {Occlusion(920, 1032, 2, 1), Occlusion(1840, 990, 2, 1),
                          Occlusion(1840, 1032, 1, 1), Occlusion(1840, 1032, 2, 1, 3)}) {
        Check(!MatchOcclusion(mismatch.bytes.data(), copy), "only valid dimensions, sampling and projection match");
    }
    auto bad = original;
    Put(bad.bytes.data(), 0x20, 7.5f);
    Check(!MatchOcclusion(bad.bytes.data(), copy) && !MatchOcclusion(nullptr, copy), "ignore a different block");
    Check(!MatchOcclusion(bad.bytes.data(), bad), "no writes to a live source");
    ResetEyeRays();
    Check(!MatchOcclusion(original.bytes.data(), copy), "no remembered occlusion survives a reset");
}

void OcclusionUsesTheSameHorizontalStep() {
    using Vec = std::array<float, 4>;
    // Equal lenses and the simulator's mirrored lenses. Both have one texture and one pixel grid.
    for (const float shift : {0.f, .2f}) {
        ResetEyeRays();
        const auto note = [](int index, int w, float scale, float centre) {
            const Rect area{0, 0, w, 1040};
            View view(area, -.15f, .05f, index, area);
            auto* block = view.context.data() + 0xC00;
            const float width = static_cast<float>(w);
            std::array<float, 16> p{};
            p[0] = scale;
            p[5] = 1;
            p[8] = -centre;
            p[11] = -1;
            Put(block, 0x40, p);
            Put(block, 0x2C0, Vec{0, 0, width, 1040});
            Put(block, 0x380, Vec{2 / (width * scale), -2.f / 1040, (-1 - 2 * centre) / scale, 1});
            Put(view.record.data(), 0x4B0, Vec{centre, 0, 0, 0});
            NoteEyeRays(view.context.data(), view.record.data());
            ViewBlock copy;
            if (!centre) Check(!CorrectEyeUpload(block, copy), "no deferred change for an already centred eye");
        };
        const auto original = Occlusion(920, 1040, 1, 1);
        OcclusionBlock copy, again;
        note(1, 920, 1, shift);
        note(0, 1840, .5f, .3f);
        if (MatchOcclusion(original.bytes.data(), copy))
            Check(Get<float>(copy.bytes.data(), 0x30) == Get<float>(original.bytes.data(), 0x30),
                  "a different projection cannot change the sample grid");
        note(0, 1840, .5f, .5f * (1 - shift));
        for (const float divisor : {1.f, 2.f}) {
            const auto left = Occlusion(920, 1040, 1, 1, divisor);
            const auto wide = Occlusion(1840, 1040, 2, 1, divisor);
            const float dx = Get<float>(wide.bytes.data(), 0x30);
            Check(MatchOcclusion(left.bytes.data(), copy) && Get<float>(copy.bytes.data(), 0x30) == dx,
                  "the second eye's horizontal AO sample step must match the first on the shared texture");
            auto expected = left;
            Put(expected.bytes.data(), 0x30, dx);
            Check(std::abs(Get<float>(copy.bytes.data(), 0x28) + 1 + shift) < .00001f, "keep the left optical centre");
            Check(!MatchOcclusion(copy.bytes.data(), again), "never halve the step twice");
            Put(copy.bytes.data(), 0x28, -1.f);
            Check(copy.bytes == expected.bytes && left.bytes == Occlusion(920, 1040, 1, 1, divisor).bytes,
                  "leave the source, vertical step and all other constants intact");
            Check(MatchOcclusion(wide.bytes.data(), copy) && Get<float>(copy.bytes.data(), 0x30) == dx,
                  "the first eye already spans the full drawing width");
        }
    }
    ResetEyeRays();
}

void AsymmetricLens() {
    using Vec = std::array<float, 4>;
    const Rect area{0, 0, 920, 1032};
    View view(area, -0.06f, 0.04f, 1, area);
    auto* block = view.context.data() + 0xC00;
    std::array<float, 16> p{};
    p[0] = p[5] = 1.f;
    p[8] = -0.2f;
    p[9] = 0.1f;
    p[11] = -1;
    Put(block, 0x40, p);
    Put(block, 0x2C0, Vec{0, 0, 920, 1032});
    Put(block, 0x380, Vec{2.f / 920, -2.f / 1032, -1.4f, 1.2f});
    Put(view.record.data(), 0x4B0, Vec{0.2f, 0, -0.1f, 0});
    const auto before = view.context;
    Check(NoteEyeRays(view.context.data(), view.record.data()), "a verified left view can have a displaced optical axis too");
    ViewBlock copy;
    Check(CorrectEyeUpload(block, copy) && view.context == before, "the original view is left intact");
    const auto ray = Get<Vec>(copy.bytes.data(), 0x380);
    Check(std::abs(ray[2] + 1.2f) < 1.e-5f && std::abs(ray[3] - 1.1f) < 1.e-5f, "one optical shift along each axis");
    const auto ao = Occlusion(920, 1032, 1, 1);
    OcclusionBlock moved;
    Check(MatchOcclusion(ao.bytes.data(), moved) && std::abs(Get<float>(moved.bytes.data(), 0x28) + 1.2f) < 1.e-5f &&
          std::abs(Get<float>(moved.bytes.data(), 0x2C) - 1.1f) < 1.e-5f, "the ambient ray follows both axes of a left lens");
    ViewBlock again;
    Check(!CorrectEyeUpload(copy.bytes.data(), again), "a correct upload never gets the correction twice");
    ResetEyeRays();
    Check(!CorrectEyeUpload(block, copy), "a new session cannot reuse the previous eye");
}

// One eye drawn alone: the game gets the left tile's record as its first and only view.
struct LoneEye {
    decima::EyeRecords eyes{};
    std::vector<std::byte> context = std::vector<std::byte>(0x12D0);
    const void* record = nullptr;

    // Tangents of the lens. The game's projection: the clip centre is -offset.
    LoneEye(float left, float right, float down, float up, int width = 920) {
        const auto w = static_cast<float>(width);
        using Vec = std::array<float, 4>;
        auto* mine = eyes.records[1].bytes.data();
        const Rect area{0, 0, width, 1032};
        Put(mine, 0x20, std::array<double, 3>{2000., 300., 100.});
        Put(mine, 0x68, std::array<float, 4>{.2f * up, .2f * down, .2f * left, .2f * right});
        Put(mine, 0x200, area);
        Put(mine, 0x89C, 1);
        const float x = 2 / (right - left), y = 2 / (up - down);
        const Vec offset{-(right + left) / (right - left), 0, -(up + down) / (up - down), 0};
        Put(mine, 0x4B0, offset);
        std::array<float, 16> p{};
        p[0] = x, p[5] = y, p[8] = -offset[0], p[9] = -offset[2], p[11] = -1;
        auto* block = context.data() + 0xC00;
        Put(context.data(), 0x200, area);
        Put(context.data(), 0x2E0, area);
        Put(block, 0x40, p);
        Put(block, 0x2C0, Vec{0, 0, w, 1032});
        Put(block, 0x380, Vec{2 / (w * x), -2 / (1032 * y), (-1 + 2 * p[8]) / x, (1 + 2 * p[9]) / y});
        const auto sent = eyes.LeftAlone();
        Check(sent.count == 1 && sent.records == mine && !Get<int>(mine, 0x89C), "the game gets one view, its first");
        record = sent.records;
    }
};

void AnEyeAloneSeesWhereThingsAre() {
    using Vec = std::array<float, 4>;
    // The field of a headset that looks farther down than up, the same for both eyes, and the left eye's own.
    for (const auto& lens : {Vec{-1.376f, 1.376f, -1.428f, .966f}, Vec{-1.376f, .839f, -1.428f, .966f}}) {
        ResetEyeRays();
        LoneEye eye(lens[0], lens[1], lens[2], lens[3]);
        const auto before = eye.context;
        auto* block = eye.context.data() + 0xC00;
        Check(IsAlone(eye.record), "the record that was sent alone is known");
        Check(!HoldToTile(eye.context.data(), eye.record) && eye.context == before, "it has its tile already: half of it would stay empty");
        Check(PrepareEye(eye.context.data(), eye.record, false), "its rays are taken up, though it is the first view");
        ViewBlock copy;
        Check(CorrectEyeUpload(block, copy) && eye.context == before, "the light gets a private copy with the right rays");
        const auto ray = Get<Vec>(copy.bytes.data(), 0x380);
        Check(std::abs(ray[2] - lens[0]) < 1.e-4f && std::abs(ray[3] - lens[3]) < 1.e-4f, "the first pixel looks along the corner of the lens");
        Check(std::abs(920 * ray[0] + ray[2] - lens[1]) < 1.e-4f && std::abs(1032 * ray[1] + ray[3] - lens[2]) < 1.e-4f,
              "and the last one along the other corner");
        const auto ao = Occlusion(920, 1032, 1.f / (2 / (lens[1] - lens[0])), 1.f / (2 / (lens[3] - lens[2])));
        OcclusionBlock moved;
        Check(MatchOcclusion(ao.bytes.data(), moved) && Get<float>(moved.bytes.data(), 0x30) == .5f * Get<float>(ao.bytes.data(), 0x30),
              "the ambient shade steps over its own half of the texture");
        Check(std::abs(Get<float>(moved.bytes.data(), 0x28) - lens[0]) < 1.e-4f && std::abs(Get<float>(moved.bytes.data(), 0x2C) - lens[3]) < 1.e-4f,
              "along the same rays");
    }
}

// Wider than its tile: its steps across are to be as long as those down, which its place in the texture makes longer by less.
void AWiderEyeStepsAsFar() {
    ResetEyeRays();
    LoneEye eye(-1.376f, .839f, -1.428f, .966f, 1152);
    Check(PrepareEye(eye.context.data(), eye.record, false), "its rays are taken up");
    const auto ao = Occlusion(1152, 1032, (.839f + 1.376f) / 2, (.966f + 1.428f) / 2);
    OcclusionBlock moved;
    const auto size = Get<std::array<float, 2>>(ao.bytes.data(), 0);
    Check(MatchOcclusion(ao.bytes.data(), moved) && std::abs(Get<float>(moved.bytes.data(), 0x30) / Get<float>(ao.bytes.data(), 0x30) - size[0] / size[1]) < 1.e-5f && size[0] / size[1] > .6f,
          "the ambient shade steps by its own part of the texture");
}

void OnlyTheEyeThatWasSentIsAlone() {
    ResetEyeRays();
    LoneEye eye(-1, 1, -1, 1);
    auto other = eye.eyes.records[1];
    Check(IsAlone(&other), "the game's copy of the record is the same view");
    Put(other.bytes.data(), 0x89C, 1);
    Check(!IsAlone(&other), "the second view of a pair is not alone");
    Put(other.bytes.data(), 0x89C, 0);
    Put(other.bytes.data(), 0x28, 300.03);
    Check(!IsAlone(&other) && !IsAlone(nullptr) && !PrepareEye(eye.context.data(), &other, false), "another camera of the game keeps its rays");
    const auto first = eye.eyes.records[1];
    for (int i = 0; i < 3; ++i) LoneEye(-1, 1, -1, 1.1f + .1f * static_cast<float>(i));
    Check(IsAlone(&first), "an eye still being drawn is known when the next ones are prepared");
    LoneEye(-1, 1, -1, 2);
    Check(!IsAlone(&first), "and forgotten later");
    LoneEye(-1, 1, -1, 1);
    ResetEyeRays();
    Check(!IsAlone(&first), "the next session starts without one");
}

void ShadowsOfAnEyeAloneStayInPlace() {
    for (int eye = 0; eye < 2; ++eye) {
        SunJob frame;
        const float x = eye ? -.0315f : .0315f;
        sun::Reset();
        // Both records are of the one eye. The game's job for it has a single slot, the other one is of an older frame.
        for (auto& record : frame.eyes.records) Put(record.bytes.data(), 0x28, 300. + (eye ? -.0315 : .0315));
        sun::Observe(frame.original, frame.eyes);
        auto alone = frame.eyes.records[1];
        Put(alone.bytes.data(), 0x89C, 0);
        Put(frame.Receiver(0), 0, alone);
        Put(frame.Receiver(0), 0x898, 4);
        std::memset(frame.Receiver(1), 0x5A, 0xA60);
        std::memset(frame.Texture(1), 0x5A, 64);
        std::memset(frame.Samples(1), 0x5A, sizeof(sun::Input));
        Put(frame.job.data(), 0x2550, std::uintptr_t{0x1234});
        sun::Input copy{};
        Check(!frame.Correct(0, copy), "a job of two views is not of an eye alone");
        Put(frame.job.data(), 0, 1);
        const auto before = frame.job;
        Check(frame.Correct(0, copy) && frame.job == before, "the shadows of an eye alone are moved to where it stands");
        for (int j = 0; j < 2; ++j) {
            const auto m = Get<SunMatrix>(frame.Samples(0), j * sizeof(SunMatrix)), fixed = Get<SunMatrix>(copy.bytes.data(), j * sizeof(SunMatrix));
            for (int k = 0; k < 3; ++k)
                Check(std::abs(m[12 + k] + .85f * m[k] - fixed[12 + k] - (.85f - x) * fixed[k]) < 1.e-6f, "the same road point hits the same sun texel");
        }
        Check(!frame.Correct(1, copy), "it has no second slot");
        Put(frame.Receiver(0), 0x28, 300.);
        Check(!frame.Correct(0, copy), "a camera that is not this eye keeps the game's shadows");
        // The next pair has both eyes again.
        SunJob both;
        sun::Observe(both.original, both.eyes);
        Check(both.Correct(0, copy) && both.Correct(1, copy), "a pair after it is served as before");
        Put(both.job.data(), 0, 1);
        Check(!both.Correct(0, copy), "one eye of a pair is not an eye alone");
    }
    sun::Reset();
}

void ToneMap() {
    std::array<std::byte, 0x60> parameters;
    parameters.fill(std::byte{0x77});
    Check(SampleWhereDrawn(parameters.data()) &&
          Get<std::array<float, 4>>(parameters.data(), 0x30) == std::array{1.f, 1.f, 0.f, 0.f} &&
          parameters[0x2F] == std::byte{0x77} && parameters[0x40] == std::byte{0x77}, "only the sampling transform changes");
    Check(!SampleWhereDrawn(nullptr), "refuse missing parameters");
}
void Interface() {
    std::array<std::byte, 0x340> renderer{}, resolver{}, shared{};
    const int texture = 0;
    Put(renderer.data(), 0xB0, static_cast<const void*>(resolver.data()));
    Put(resolver.data(), 0x338, static_cast<const void*>(shared.data()));
    Put(shared.data(), 0x20, static_cast<const void*>(&texture));
    Check(EmptyInterface(renderer.data()) == &texture, "follow the renderer to its empty texture");
    Put(resolver.data(), 0x338, static_cast<const void*>(nullptr));
    Check(!EmptyInterface(renderer.data()) && !EmptyInterface(nullptr), "a missing link leaves the interface alone");
}
}  // namespace

void FogKnowsTheWholeTarget() {
    using Size = std::array<std::int32_t, 2>;
    std::vector<std::byte> context(0x12D0), target(0x40);
    const Rect rectangle{0, 0, 1432, 1616}, after{5, 6, 7, 8};
    const Size drawn{1432, 1616}, whole{3584, 2016};
    const auto sized = [&](std::uint32_t width, std::uint32_t height) { Put(target.data(), 0x2C, width | height << 15 | 1u << 14 | 1u << 29); };
    Put(context.data(), 0x10C0, rectangle);
    Put(context.data(), 0x10D0, drawn);
    Put(context.data(), 0x10D8, after);
    const auto during = [&](const void* of) {
        const SizeOfTarget held(context.data(), of);
        return Get<Size>(context.data(), 0x10D0);
    };
    const auto left_alone = [&] {
        return Get<Size>(context.data(), 0x10D0) == drawn && Get<Rect>(context.data(), 0x10C0) == rectangle &&
               Get<Rect>(context.data(), 0x10D8) == after;
    };
    sized(3584, 2016);
    Check(during(target.data()) == whole, "the fog finds the left eye's part in the whole target, not in what is drawn of it");
    Check(left_alone(), "and the context is as the game made it when the fog is filled");
    sized(1432, 1616);
    Check(during(target.data()) == drawn && left_alone(), "a target as large as the drawn part changes nothing");
    sized(1024, 2016);
    Check(during(target.data()) == drawn && left_alone(), "a texture that cannot hold what is drawn is not the target");
    Check(during(nullptr) == drawn && left_alone(), "without a target nothing changes");
    const SizeOfTarget nowhere(nullptr, target.data());
}

int main() {
    SunSelectionSeesBothEyes();
    OnlySharedCameraShadowsMove();
    UploadRejectsBeforeCopying();
    Interface();
    FirstEyeDrawsInItsTile();
    OcclusionSeesTheVisibleHalf();
    OcclusionUsesTheSameHorizontalStep();
    AsymmetricLens();
    AnEyeAloneSeesWhereThingsAre();
    AWiderEyeStepsAsFar();
    OnlyTheEyeThatWasSentIsAlone();
    ShadowsOfAnEyeAloneStayInPlace();
    BloomUsesOnlyItsOwnPixels();
    OtherViewsDrawEverywhere();
    FogOfTheGame();
    FogKnowsTheWholeTarget();
    ToneMap();
}
