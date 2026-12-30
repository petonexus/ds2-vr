#include "decima/dlss.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "decima/display_size.h"
#include "decima/graphics_options.h"
#include "decima/render_settings.h"
#include "decima/fsr_input.h"

namespace decima::dlss {
namespace {

constexpr std::size_t kApp = 0xA1BB550, kAppTable = 0x3223D30, kUpscaler = 0xA1BB630;  // of the executable
constexpr std::size_t kHasDlss = 0x0A;                                             // of the upscaler
constexpr std::size_t kOptionAntialiasing = 0x808 + 0x8C, kOptionUpscaler = 0x808 + 0xC4, kRestarted = 0x11DB;  // of the app
constexpr std::size_t kTemporal = 0xB0, kJitter = 0x5D0;                           // of the renderer, and of what it points to
constexpr std::size_t kViewport = 0x200;                                           // of a record
constexpr std::size_t kDrawn = 0x00, kShown = 0x08, kCommands = 0x40, kColour = 0x48, kOutput = 0x58, kMotion = 0x78;  // of the arguments
constexpr std::size_t kHintPicture = 0x98;
constexpr std::size_t kMotionScale = 0x148, kRestart = 0x19B;                      // of the constants
constexpr std::size_t kTag = 0x40, kTagType = 0x28, kTagExtent = 0x30, kTags = 6;  // Streamline's ResourceTag
enum Type : std::uint32_t { kDepth = 0, kColor = 3, kHint = 29 };                  // Streamline's BufferType

struct Extent {
    std::uint32_t top, left, width, height;
};

bool Read(const void* from, std::size_t offset, auto& to) noexcept {
    SIZE_T read = 0;
    return from && ReadProcessMemory(GetCurrentProcess(), static_cast<const std::byte*>(from) + offset, &to, sizeof to, &read) &&
           read == sizeof to;
}

bool Write(void* to, std::size_t offset, const auto& value) noexcept {
    __try {
        std::memcpy(static_cast<std::byte*>(to) + offset, &value, sizeof value);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

template <class T>
T Get(const auto& bytes, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof value);
    return value;
}

void Put(auto& bytes, std::size_t offset, const auto& value) noexcept {
    std::memcpy(bytes.data() + offset, &value, sizeof value);
}

Picture GetPicture(const Arguments& arguments, std::size_t offset) noexcept {
    return {Get<void*>(arguments.bytes, offset), Get<std::uint32_t>(arguments.bytes, offset + sizeof(void*))};
}

void PutPicture(Arguments& arguments, std::size_t offset, const Picture& picture) noexcept {
    Put(arguments.bytes, offset, picture.resource);
    Put(arguments.bytes, offset + sizeof(void*), picture.state);
}

std::optional<Options> ReadOptions(const void* game, std::byte*& app) noexcept {
    const void* table = nullptr;
    Options now{-1, -1};
    if (!Read(game, kApp, app) || !Read(app, 0, table) || table != static_cast<const std::byte*>(game) + kAppTable ||
        !Read(app, kOptionAntialiasing, now.antialiasing) || now.antialiasing < 0 || now.antialiasing > 6 ||
        !Read(app, kOptionUpscaler, now.upscaler) || now.upscaler < 0 || now.upscaler > 4) return {};
    return now;
}

// How much of an eye drawn at this size its middle takes, in blocks of eight pixels.
Size MiddleDrawn(Size eye) noexcept {
    const auto part = [](std::int32_t size, float share) {
        return std::max(8, 8 * static_cast<std::int32_t>(std::lround(static_cast<float>(size) * share / 8)));
    };
    return {part(eye.width, .55f), part(eye.height, .45f)};
}

}  // namespace

Size Arguments::shown() const noexcept { return Get<Size>(bytes, kShown); }
void* Arguments::commands() const noexcept { return Get<void*>(bytes, kCommands); }
Picture Arguments::colour() const noexcept { return GetPicture(*this, kColour); }
Picture Arguments::output() const noexcept { return GetPicture(*this, kOutput); }
Picture Arguments::depth() const noexcept { return GetPicture(*this, 0x68); }
Picture Arguments::motion() const noexcept { return GetPicture(*this, kMotion); }
Picture Arguments::hint() const noexcept { return GetPicture(*this, kHintPicture); }

std::optional<Arguments> ReadArguments(const void* arguments) noexcept {
    Arguments copy;
    return Read(arguments, 0, copy.bytes) ? std::optional(copy) : std::nullopt;
}

std::optional<Constants> ReadConstants(const void* constants) noexcept {
    Constants copy;
    return Read(constants, 0, copy.bytes) ? std::optional(copy) : std::nullopt;
}

Tile TileOf(Size drawn, Size shown, Eye eye) noexcept {
    const auto drawn_split = static_cast<std::int32_t>(EyeSplit(drawn.width));
    const auto shown_split = static_cast<std::int32_t>(EyeSplit(shown.width));
    if (eye == Eye::Left) return {0, 0, {drawn_split, drawn.height}, {shown_split, shown.height}};
    return {drawn_split, shown_split, {drawn.width - drawn_split, drawn.height}, {shown.width - shown_split, shown.height}};
}

std::optional<MiddleSize> MiddleSizeOf(Size drawn, Size shown) noexcept {
    // Twice the last one is as dense as the headset's image (render::DenseEyes::kDensity): more would not be seen.
    constexpr std::array kParts{.55f, .6f, .65f, .7f, .75f};
    if (drawn.width < 16 || shown.width < 16) return {};
    const auto fills = MiddleDrawn(TileOf(drawn, shown, Eye::Left).drawn);
    for (std::size_t i = kParts.size(); i-- > 0;) {
        // Through the same steps as a pair that is drawn at this part. A plain share would now and then be a block too large.
        const float scale = SnapEyeScale(kParts[i], shown.width, shown.height);
        const Size pair{DrawnLength(shown.width, scale), DrawnLength(shown.height, scale)};
        const auto middle = MiddleDrawn(TileOf(pair, shown, Eye::Left).drawn);
        if (middle.width <= fills.width && middle.height <= fills.height)
            return MiddleSize{static_cast<std::uint32_t>(i), {2 * middle.width, 2 * middle.height}};
    }
    return {};
}

std::optional<MiddleSize> WholeSizeOf(Size drawn, Size shown) noexcept {
    if (drawn.width < 16 || shown.width < 16) return {};
    const auto eye = TileOf(drawn, shown, Eye::Left);
    const Size made{WholeLength(eye.shown.width), WholeLength(eye.shown.height)};
    if (made.width > 2 * eye.drawn.width || made.height > 2 * eye.drawn.height) return {};
    return MiddleSize{kWholeNumber, made};
}

Tile PartOf(const Tile& eye, std::array<float, 2> ahead, const MiddleSize& size, Size image) noexcept {
    return WholeEye(size) ? Tile{eye.drawn_left, 0, eye.drawn, size.made, eye.drawn_top} : MiddleOf(eye, ahead, size.made, image);
}

namespace {
// One way of a middle whose pixels stand on the image's: where it begins and how long it is, as drawn. Of the places within a block of eight
// around straight ahead the one that begins nearest to a pixel of the image. Nothing when DLSS would have to enlarge by more than two.
std::optional<std::array<std::int32_t, 2>> OnPixels(std::int32_t eye, float at, std::int32_t made, std::int32_t image) noexcept {
    if (image <= 0 || made <= 0) return {};
    const double each = static_cast<double>(image) / eye;  // pixels of the image for one that is drawn
    const auto length = static_cast<std::int32_t>(std::lround(made / each));
    if (2 * length < made || length > eye) return {};
    const auto middle = static_cast<std::int32_t>(std::lround(static_cast<float>(eye) * at - static_cast<float>(length) / 2));
    std::array<std::int32_t, 2> best{std::clamp(middle, 0, eye - length), length};
    double least = 1;
    for (std::int32_t away = 0; away <= 8; ++away)
        for (const std::int32_t start : {middle - away, middle + away}) {
            if (start < 0 || start > eye - length) continue;
            const double first = start * each - (made - length * each) / 2, off = std::abs(first - std::round(first));
            if (off < least - .01) least = off, best[0] = start;
        }
    return best;
}
}  // namespace

Tile MiddleOf(const Tile& eye, std::array<float, 2> ahead, Size made, Size image) noexcept {
    const auto across = OnPixels(eye.drawn.width, ahead[0], made.width, image.width), down = OnPixels(eye.drawn.height, ahead[1], made.height, image.height);
    if (across && down) return {eye.drawn_left + (*across)[0], 0, {(*across)[1], (*down)[1]}, made, eye.drawn_top + (*down)[0]};
    const auto drawn = MiddleDrawn(eye.drawn);
    const auto from = [](std::int32_t size, std::int32_t length, float at) {
        const auto start = 8 * static_cast<std::int32_t>(std::lround((static_cast<float>(size) * at - static_cast<float>(length) / 2) / 8));
        return std::clamp(start, 0, std::max(0, size - length));
    };
    return {eye.drawn_left + from(eye.drawn.width, drawn.width, ahead[0]), 0, drawn, made,
            eye.drawn_top + from(eye.drawn.height, drawn.height, ahead[1])};
}

Arguments Together(const Arguments& whole, Size drawn) noexcept {
    auto both = whole;
    Put(both.bytes, kDrawn, drawn);
    return both;
}

Arguments Alone(const Arguments& whole, const Tile& tile) noexcept {
    auto mine = Together(whole, tile.drawn);
    Put(mine.bytes, kShown, tile.shown);
    return mine;
}

Arguments Alone(const Arguments& whole, const Tile& tile, Picture output, Picture motion, Picture hint) noexcept {
    auto mine = Alone(whole, tile);
    PutPicture(mine, kOutput, output);
    PutPicture(mine, kMotion, motion);
    if (hint.resource) PutPicture(mine, kHintPicture, hint);
    return mine;
}

bool MoveTags(void* tags, std::uint32_t count, const Tile& tile, bool copied_hint) noexcept {
    std::array<std::byte, kTag * kTags> all;
    if (count != kTags || !Read(tags, 0, all)) return false;
    for (std::size_t at = 0; at < all.size(); at += kTag) {
        const auto type = Get<std::uint32_t>(all, at + kTagType);
        auto extent = Get<Extent>(all, at + kTagExtent);
        if (extent.left != 0 || extent.top != 0) return false;
        if (type != kDepth && type != kColor && (type != kHint || copied_hint)) continue;
        extent.left = static_cast<std::uint32_t>(tile.drawn_left);
        extent.top = static_cast<std::uint32_t>(tile.drawn_top);
        Put(all, at + kTagExtent, extent);
    }
    return Write(tags, 0, all);
}

Constants Of(const Constants& whole, Eye eye, Size drawn, bool restart) noexcept {
    auto mine = whole;
    if (eye == Eye::Right && drawn.width > 0) {
        const auto right_width = drawn.width - EyeSplit(drawn.width);
        const float scale = static_cast<float>(drawn.width) / static_cast<float>(right_width);
        Put(mine.bytes, kMotionScale, scale * Get<float>(whole.bytes, kMotionScale));
    }
    if (restart) mine.bytes[kRestart] = std::byte{1};
    return mine;
}

Constants OfMiddle(const Constants& eye, Size drawn, Size middle, bool restart) noexcept {
    auto mine = eye;
    auto scale = Get<std::array<float, 2>>(eye.bytes, kMotionScale);
    scale[0] *= static_cast<float>(drawn.width) / static_cast<float>(middle.width);
    scale[1] *= static_cast<float>(drawn.height) / static_cast<float>(middle.height);
    Put(mine.bytes, kMotionScale, scale);
    if (restart) mine.bytes[kRestart] = std::byte{1};
    return mine;
}

bool Restarted(const void* app) noexcept {
    std::uint8_t restarted = 0;
    return Read(app, kRestarted, restarted) && restarted != 0;
}

Size DrawnSize(const EyeRecords& eyes) noexcept {
    const auto rect = Get<std::array<std::int32_t, 4>>(eyes.right().bytes, kViewport);
    return {rect[2], rect[3]};
}

std::optional<std::array<float, 2>> ReadJitter(const void* renderer) noexcept {
    const void* temporal = nullptr;
    std::array<float, 2> pixels;
    if (!Read(renderer, kTemporal, temporal) || !Read(temporal, kJitter, pixels) ||
        !(std::abs(pixels[0]) <= 1 && std::abs(pixels[1]) <= 1)) return {};
    return pixels;
}

bool JitterEyes(EyeRecords& eyes, std::array<float, 2> pixels, JitterRecord& jitter) noexcept {
    // The caller falls back without DLSS if either viewport is invalid. Check both before shifting either one.
    alignas(16) std::array<std::array<float, 4>, 2> offsets;
    for (std::size_t i = 0; i < eyes.records.size(); ++i) {
        const auto rect = Get<std::array<std::int32_t, 4>>(eyes.records[i].bytes, kViewport);
        const auto width = static_cast<std::int64_t>(rect[2]) - rect[0];
        const auto height = static_cast<std::int64_t>(rect[3]) - rect[1];
        if (width <= 0 || height <= 0) return false;
        offsets[i] = {2 * pixels[0] / static_cast<float>(width), -2 * pixels[1] / static_cast<float>(height), 0, 0};
    }
    for (std::size_t i = 0; i < eyes.records.size(); ++i)
        jitter(eyes.records[i].bytes.data(), offsets[i].data());
    return true;
}

namespace {
bool ReplaceOption(std::byte* app, std::size_t at, std::int32_t from, std::int32_t to) noexcept {
    if (from == to) return true;
    auto* field = reinterpret_cast<volatile LONG*>(app + at);
    if (reinterpret_cast<std::uintptr_t>(field) % alignof(LONG)) return false;
    __try {
        return InterlockedCompareExchange(field, to, from) == from;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool ReplaceOptions(const void* game, std::byte* app, Options from, Options to) noexcept {
    if (!ReplaceOption(app, kOptionAntialiasing, from.antialiasing, to.antialiasing)) return false;
    if (from.upscaler == to.upscaler) return true;
    const auto still_ours = [&] {
        std::byte* current = nullptr;
        return ReadOptions(game, current) == Options{to.antialiasing, from.upscaler} && current == app;
    };
    if (!still_ours()) return false;
    if (ReplaceOption(app, kOptionUpscaler, from.upscaler, to.upscaler)) return true;
    // The second field was refused. Undo only our own first write while both fields still match.
    if (from.antialiasing != to.antialiasing && still_ours())
        ReplaceOption(app, kOptionAntialiasing, to.antialiasing, from.antialiasing);
    return false;
}
}  // namespace

std::optional<OptionChange> SwapOptions(const void* game, Options next, std::optional<Options> expected,
                                        const void* expected_app) noexcept {
    std::byte* app = nullptr;
    const auto before = ReadOptions(game, app);
    if (!before || (expected && before != expected) || (expected_app && (expected_app != app || !ApplyIdle(app)))) return {};
    // The fallback changes the live options, independently of the queued resize.
    // Never block returning an earlier loan if the guard went away meanwhile.
    if (*before != next && !fsr::selection.MayBorrowGraphics()) return {};
    if (!ReplaceOptions(game, app, *before, next)) return {};
    return OptionChange{game, app, *before, next};
}

bool RestoreOptions(const void* game, std::optional<OptionChange>& change) noexcept {
    const auto held = std::exchange(change, std::nullopt);
    if (!held || held->before == held->active) return true;
    if (game != held->game) return false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::byte* app = nullptr;
        const auto current = ReadOptions(game, app);
        if (!current || app != held->app) return false;
        if (*current == held->before) return true;
        if (*current != held->active) return false;
        if (ReplaceOptions(game, app, *current, held->before)) return true;
        // A single immediate retry, with the same identity and value checks, before leaving this callback.
    }
    return false;
}

std::string FsrState(const void* game) {
    std::byte* app = nullptr;
    const void *table = nullptr, *upscaler = nullptr, *streamline = nullptr, *direct = nullptr;
    const auto options = ReadOptions(game, app);
    const auto value = [](const void* item, std::size_t offset) {
        std::uint8_t flag = 0;
        return Read(item, offset, flag) ? std::to_string(flag) : "unknown";
    };
    const bool verified = Read(app, 0, table) && table == static_cast<const std::byte*>(game) + kAppTable;
    const bool present = Read(game, kUpscaler, upscaler) && upscaler;
    return "app=" + std::to_string(verified) + " AA=" + std::to_string(options ? options->antialiasing : -1) +
           " method=" + std::to_string(options ? options->upscaler : -1) + " enabled=" + value(app, 0x70) +
           " backend=" + (Read(app, 0x1038, streamline) ? (streamline ? "present" : "null") : "unknown") +
           " upscaler=" + std::to_string(present) + " dlss=" + value(upscaler, kHasDlss) +
           " direct=" + (Read(upscaler, 0xA8, direct) ? (direct ? "present" : "null") : "unknown") +
           " fsr=" + value(upscaler, 0xB) + " available=" + std::to_string(fsr::Available(upscaler));
}

bool RadeonReady(const void* game) noexcept {
    std::byte* app = nullptr;
    const void *upscaler = nullptr, *direct = nullptr;
    std::uint8_t dlss = 1;
    std::uint32_t frame_generation = 1;
    return ReadOptions(game, app) && Read(app, 0x808 + 0x100, frame_generation) && !frame_generation &&
           Read(game, kUpscaler, upscaler) && Read(upscaler, kHasDlss, dlss) && !dlss &&
           Read(upscaler, 0xA8, direct) && !direct && fsr::Available(upscaler);
}

bool FsrOnly(const void* game) noexcept {
    std::byte* app = nullptr;
    if (fsr::selection.route() == fsr::Route::Radeon)
        return fsr::selection.ProtectedPlayer() && ReadOptions(game, app) == fsr::kFsr && RadeonReady(game);
    const void* upscaler = nullptr;
    const void *streamline = nullptr, *direct = nullptr;
    // With Streamline off the game probes NGX separately. Capability at +0xA is independent of a live feature at +0xA8.
    std::uint8_t enabled = 1;
    return fsr::NativeTrial() && ReadOptions(game, app) == fsr::kFsr && Read(app, 0x70, enabled) && !enabled &&
           Read(app, 0x1038, streamline) && !streamline && Read(game, kUpscaler, upscaler) &&
           Read(upscaler, 0xA8, direct) && !direct && fsr::Available(upscaler);
}

namespace {
bool PicoProfile(const void* game, const void* expected_app, Options expected, bool borrowed) noexcept {
    if (!fsr::selection.MayBorrowGraphics() || fsr::selection.route() == fsr::Route::Radeon) return false;
    std::byte* app = nullptr;
    const void* upscaler = nullptr;
    std::uint8_t has = 0;
    std::uint32_t frame_generation = 1, dynamic = 1, quality = 0;
    if (ReadOptions(game, app) != (borrowed ? kDlss : expected) || (expected_app && expected_app != app) ||
        (borrowed && !ApplyIdle(app))) return false;
    if (expected != kPico) {
        std::array<std::byte, kGraphicsOptionsBytes> queued{};
        if (expected != kPicoAa || !expected_app || !fsr::selection.ProtectedPlayer() || !ApplyIdle(app) ||
            !Read(app, 0x910, queued) || Get<std::int32_t>(queued, 0x8C) != kPicoAa.antialiasing ||
            Get<std::int32_t>(queued, 0xC4) != 0 || Get<std::uint32_t>(queued, 0xC8) != 3 ||
            Get<std::uint32_t>(queued, 0x50) || Get<std::uint32_t>(queued, 0x100)) return false;
    }
    return Read(app, 0x808 + 0x100, frame_generation) && !frame_generation &&
           Read(app, 0x808 + 0x50, dynamic) && !dynamic && Read(app, 0x808 + 0xC8, quality) && quality == 3 &&
           Read(game, kUpscaler, upscaler) &&
           Read(upscaler, kHasDlss, has) && has == 1;
}

}  // namespace

bool CanReplacePico(const void* game, const void* expected_app, Options expected) noexcept {
    return PicoProfile(game, expected_app, expected, false);
}

bool PicoHeld(const OptionChange& loan) noexcept {
    return loan.app && loan.active == kDlss && PicoProfile(loan.game, loan.app, loan.before, true);
}

namespace {
// Order matters only for conditional writes. Quality is observed, never changed.
constexpr std::size_t kQueued = 0x910, kActive = 0x808;
constexpr std::array<std::size_t, 5> kInputFields{0x8C, 0xC4, kDynamicTarget, 0x100, 0xC8};
using Input = std::array<std::int32_t, kInputFields.size()>;

std::optional<Input> ReadInput(const void* app, std::size_t at) noexcept {
    std::array<std::byte, kGraphicsOptionsBytes> bytes{};
    if (!Read(app, at, bytes)) return {};
    Input input{};
    for (std::size_t i = 0; i < input.size(); ++i) input[i] = Get<std::int32_t>(bytes, kInputFields[i]);
    return input;
}

bool SameRequest(const void* game, std::byte* owner, const Input& expected) noexcept {
    std::byte* app = nullptr;
    std::uint8_t pending = 0;
    return ReadOptions(game, app) && app == owner && Read(app, kPendingChangeAt, pending) && pending == 1 &&
           ReadInput(app, kQueued) == expected;
}

// The menu may have queued a later request. Do not replace its entire block.
// Roll back only our own completed writes, on the same application.
bool ChangeRequest(const void* game, std::byte* app, const Input& from, const Input& to) noexcept {
    Input expected = from;
    for (std::size_t i = 0; i < from.size(); ++i) {
        if (from[i] == to[i]) continue;
        if (!SameRequest(game, app, expected) || !ReplaceOption(app, kQueued + kInputFields[i], from[i], to[i])) break;
        expected[i] = to[i];
    }
    if (expected == to && SameRequest(game, app, to)) return true;
    for (auto i = from.size(); i-- > 0;) {
        if (expected[i] == from[i]) continue;
        if (!SameRequest(game, app, expected) || !ReplaceOption(app, kQueued + kInputFields[i], expected[i], from[i])) break;
        expected[i] = from[i];
    }
    return false;
}
}  // namespace

NativeInput::Change NativeInput::Prepare(const void* game, void* applying, const fsr::Selection& player) noexcept {
    std::byte* app = nullptr;
    const void* upscaler = nullptr;
    std::uint8_t has = 0;
    if (!applying || !player.ProtectedPlayer() || !ReadOptions(game, app) || app != applying) {
        owner_ = nullptr;
        return Change::None;
    }
    if (player.route() == fsr::Route::Radeon) {
        if (!RadeonReady(game)) return Change::None;
    } else if (!Read(game, kUpscaler, upscaler) || !Read(upscaler, kHasDlss, has) || has != 1) return Change::None;
    const auto request = ReadInput(app, kQueued);
    if (!request || !SameRequest(game, app, *request)) return Change::None;
    if (owner_ && (app != owner_ || *request != normalized_)) owner_ = nullptr;
    const auto [aa, method, dynamic, generation, quality] = *request;
    if (aa < 0 || aa > 6 || method < 0 || method > 4 || generation < 0 || generation > 3 ||
        !KnownDynamicTarget(dynamic) || quality < 0 || quality > 6 || (method && aa != method + 2)) return Change::None;
    if ((method == 1 || method == 2) && quality != 6 && (quality > 3 || (method == 1 && quality == 0)))
        return Change::None;
    // Preserve native Off or PICO AA. Method off with DLAA/FSR/XeAA still
    // produces a temporal profile that cannot be used to start the pair.
    const Input native{aa == 0 && !method ? 0 : kPicoAa.antialiasing, 0, 0, 0, quality};
    if (native == *request || !ChangeRequest(game, app, *request, native)) return Change::None;
    owner_ = app;
    original_ = *request;
    normalized_ = native;
    return aa == kPico.antialiasing && method == kPico.upscaler && quality == 3 && !dynamic && !generation
        ? Change::PicoQuality : Change::Native;
}

bool NativeInput::Applied(const void* game, const void* app) const noexcept {
    std::byte* current = nullptr;
    return owner_ && app == owner_ && ReadOptions(game, current) && current == app && ApplyIdle(app) &&
           ReadInput(app, kActive) == normalized_ && ReadInput(app, kQueued) == normalized_ && ApplyIdle(app);
}

bool NativeInput::Restore(const void* game, void* applying) noexcept {
    // A different app, a new request or an outstanding eye loan ends our right
    // to undo these fields. Never schedule a write against a later menu edit.
    auto* app = std::exchange(owner_, nullptr);
    return app && app == applying && ReadInput(app, kActive) == normalized_ &&
           ChangeRequest(game, app, normalized_, original_);
}

bool Asked(const void* game) noexcept {
    std::byte* app = nullptr;
    const void* upscaler = nullptr;
    std::uint8_t has = 0;
    const auto selected = ReadOptions(game, app);
    if (selected == fsr::kFsr) return FsrOnly(game);
    return selected == kDlss && Read(game, kUpscaler, upscaler) && Read(upscaler, kHasDlss, has) && has == 1;
}

}  // namespace decima::dlss
