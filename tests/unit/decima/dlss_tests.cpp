#include "decima/dlss.h"
#include "decima/fsr_input.h"
#include "decima/render_settings.h"
#include "decima/sky_motion.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
using namespace decima::dlss;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "dlss: %s\n", why);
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

constexpr Size kShown{3440, 1440}, kDrawn{2064, 864};

void EachEyeGetsItsPart() {
    const auto left = TileOf(kDrawn, kShown, Eye::Left), right = TileOf(kDrawn, kShown, Eye::Right);
    Check(left.drawn_left == 0 && left.shown_left == 0 && left.drawn == Size{1032, 864} && left.shown == Size{1720, 1440}, "the left half");
    Check(right.drawn_left == 1032 && right.shown_left == 1720 && right.drawn == Size{1032, 864} && right.shown == Size{1720, 1440},
          "the right half, as large as the left one");
    const auto uneven = TileOf({1720, 720}, kShown, Eye::Right);
    Check(uneven.drawn_left == 856 && uneven.drawn.width == 864, "the right eye starts where its record draws, not in the middle");

    Arguments whole{};
    int list = 0, colour = 0, out = 0, vectors = 0, own_out = 0, own_vectors = 0;
    Put(&whole, 0x00, kShown);  // the game says so whatever it drew
    Put(&whole, 0x08, kShown);
    Put(&whole, 0x40, &list);
    Put(&whole, 0x48, &colour);
    Put(&whole, 0x58, &out);
    Put(&whole, 0x60, 8u);
    Put(&whole, 0x78, &vectors);
    Put(&whole, 0x80, 0xC0u);
    int mask = 0, own_mask = 0;
    Put(&whole, 0x98, &mask);
    Put(&whole, 0xA0, 0xC0u);
    const auto read = ReadArguments(&whole);
    Check(read && read->shown() == kShown && read->commands() == &list && read->output() == Picture{&out, 8} &&
              read->motion() == Picture{&vectors, 0xC0}, "read what the game gives");
    Check(!ReadArguments(nullptr) && !ReadConstants(nullptr), "refuse what cannot be read");

    const auto first = Alone(whole, left);
    Check(Get<Size>(&first, 0x00) == left.drawn && Get<Size>(&first, 0x08) == left.shown && first.output() == whole.output() &&
              first.motion() == whole.motion(), "the left eye works on the game's own pictures");
    const auto second = Alone(whole, right, {&own_out, 8}, {&own_vectors, 0x40});
    Check(Get<Size>(&second, 0x00) == right.drawn && Get<Size>(&second, 0x08) == right.shown &&
              second.output() == Picture{&own_out, 8} && second.motion() == Picture{&own_vectors, 0x40} &&
              Get<void*>(&second, 0x48) == &colour && second.commands() == &list, "the right eye has its own output and motion, and shares the rest");
    const auto both = Together(whole, kDrawn);
    Check(Get<Size>(&both, 0x00) == kDrawn && both.shown() == kShown && both.output() == whole.output(), "or both eyes as one picture");
    const auto copied = Alone(whole, right, {&own_out, 8}, {&own_vectors, 0x40}, {&own_mask, 0x40});
    Check(first.hint() == Picture{&mask, 0xC0} && second.hint() == first.hint() && both.hint() == first.hint(),
          "the left eye and both fallback paths preserve the game's hint and state");
    Check(copied.hint() == Picture{&own_mask, 0x40} && copied.motion() == second.motion() && copied.output() == second.output(),
          "the right eye can receive a private hint with its own state");
}

void TagsPointAtTheEye() {
    struct Tag {
        std::array<std::byte, 0x28> head;
        std::uint32_t type, lifecycle, top, left, width, height;
    };
    static_assert(sizeof(Tag) == 0x40);
    std::array<Tag, 6> tags{};
    constexpr std::array<std::uint32_t, 6> types{3, 4, 0, 1, 29, 13};  // colour, output, depth, motion, hint, exposure
    for (std::size_t i = 0; i < tags.size(); ++i) tags[i] = {{}, types[i], 1, 0, 0, 1032, 864};
    const auto before = tags;
    const auto tile = TileOf(kDrawn, kShown, Eye::Right);
    Check(!MoveTags(tags.data(), 5, tile) && !MoveTags(nullptr, 6, tile), "only the six tags of the game's own call");
    Check(MoveTags(tags.data(), 6, tile), "take the six");
    for (std::size_t i = 0; i < tags.size(); ++i) {
        const bool moves = types[i] == 3 || types[i] == 0 || types[i] == 29;
        Check(tags[i].left == (moves ? 1032u : 0u) && tags[i].top == 0 && tags[i].width == 1032 && tags[i].height == 864,
              "colour, depth and hint are read where the eye is, output and motion at the corner");
    }
    const auto moved = tags;
    Check(!MoveTags(tags.data(), 6, tile) && !std::memcmp(&tags, &moved, sizeof tags), "tags that do not start at the corner are left alone");
    tags = before;
    Check(MoveTags(tags.data(), 6, TileOf(kDrawn, kShown, Eye::Left)) && !std::memcmp(&tags, &before, sizeof tags), "the left eye is at the corner");
    Check(MoveTags(tags.data(), 6, tile, true) && tags[4].left == 0 && tags[0].left == 1032 && tags[2].left == 1032 &&
              tags[1].left == 0 && tags[3].left == 0 && tags[5].left == 0,
          "a copied hint is at the origin while colour and depth remain on the right");
}

void TheMiddleOfAnEye() {
    constexpr Size drawn{2144, 1208}, shown{3584, 2016};
    const auto right = TileOf(drawn, shown, Eye::Right);
    const auto middle = MiddleOf(right, {.4124f, .4375f}, {1184, 1088});
    Check(middle.drawn == Size{592, 544} && middle.shown == Size{1184, 1088}, "a bit over half of the eye, at the size asked for");
    Check(middle.drawn_left == 1072 + 144 && middle.drawn_top == 256, "around straight ahead, in blocks of eight pixels");
    const auto edge = MiddleOf(right, {.99f, .01f}, {1184, 1088});
    Check(edge.drawn_left == 1072 + 480 && edge.drawn_top == 0 && edge.drawn == middle.drawn, "never past the eye, and never another size");

    Constants eye{};
    Put(&eye, 0x140, std::array{0.25f, -0.375f});
    Put(&eye, 0x148, std::array{-1.f, 0.5f});
    const auto mine = OfMiddle(eye, right.drawn, middle.drawn, false);
    const auto scale = Get<std::array<float, 2>>(&mine, 0x148);
    Check(std::abs(scale[0] * 592 + 1072.f) < .01f && std::abs(scale[1] * 544 - 604.f) < .01f, "a step is as many pixels as in the whole eye");
    Check(Get<std::array<float, 2>>(&mine, 0x140) == std::array{0.25f, -0.375f}, "the jitter is in pixels already");
    const auto again = OfMiddle(eye, right.drawn, middle.drawn, true);
    Check(Get<std::uint8_t>(&mine, 0x19B) == 0 && Get<std::uint8_t>(&again, 0x19B) == 1, "it can start anew");

    struct Tag {
        std::array<std::byte, 0x28> head;
        std::uint32_t type, lifecycle, top, left, width, height;
    };
    std::array<Tag, 6> tags{};
    constexpr std::array<std::uint32_t, 6> types{3, 4, 0, 1, 29, 13};
    for (std::size_t i = 0; i < tags.size(); ++i) tags[i] = {{}, types[i], 1, 0, 0, 592, 544};
    Check(MoveTags(tags.data(), 6, middle, true) && tags[0].left == 1216 && tags[0].top == 256 && tags[2].top == 256 && tags[1].top == 0 &&
              tags[3].top == 0 && tags[4].top == 0, "colour and depth are read where the middle is, its own pictures at the corner");
}

// The quality slider goes from 50 to 100% while the game runs.
void TheMiddleKeepsToAFewSizes() {
    const auto drawn_at = [](Size shown, float part) {
        const float scale = decima::SnapEyeScale(part, shown.width, shown.height);
        return Size{decima::DrawnLength(shown.width, scale), decima::DrawnLength(shown.height, scale)};
    };
    constexpr Size headset{3584, 2016};
    const auto detail = MiddleSizeOf(drawn_at(headset, .6f), headset), sharp = MiddleSizeOf(drawn_at(headset, .85f), headset);
    Check(detail == MiddleSize{1, {1184, 1088}}, "at 60% as large as ever");
    Check(sharp == MiddleSize{4, {1472, 1360}} && MiddleSizeOf(headset, headset) == sharp, "from 75% on one size, which fills the headset's image");
    Check(!MiddleSizeOf(drawn_at(headset, .5f), headset) && !MiddleSizeOf({}, headset) && !MiddleSizeOf(headset, {}), "none where it would add nothing");

    for (const auto shown : {headset, Size{3072, 1728}, Size{3440, 1440}, Size{3664, 1920}, Size{4128, 2208}, Size{4096, 2304}, Size{2688, 1512}, Size{3360, 1760}}) {
        std::vector<Size> sizes(5);
        for (int percent = 50; percent <= 100; ++percent) {
            const auto drawn = drawn_at(shown, static_cast<float>(percent) / 100);
            const auto size = MiddleSizeOf(drawn, shown);
            Check(size.has_value() == (percent >= 55), "every quality from 55% on has one");
            if (!size) continue;
            Check(size->number < sizes.size(), "one of five");
            auto& known = sizes[size->number];
            Check(!known.width || known == size->made, "a number stands for one size, or DLSS is made anew");
            known = size->made;
            const auto middle = MiddleOf(TileOf(drawn, shown, Eye::Right), {.45f, .5f}, size->made);
            Check(middle.shown.width <= 2 * middle.drawn.width && middle.shown.height <= 2 * middle.drawn.height, "never more than DLSS takes");
            Check(middle.shown.width > middle.drawn.width && middle.shown.height > middle.drawn.height, "and always more than was drawn");
            if (percent <= 75 && percent % 5 == 0)
                Check(middle.shown == Size{2 * middle.drawn.width, 2 * middle.drawn.height}, "up to 75% each step of the slider gets all that DLSS gives");
            const auto eye = TileOf(drawn, shown, Eye::Right);
            for (const float at : {.42f, .45f, .574f}) {
                const Size image{3 * eye.shown.width / 2, 3 * eye.shown.height / 2};
                const auto as_before = MiddleOf(eye, {at, .4427f}, size->made), on = MiddleOf(eye, {at, .4427f}, size->made, image);
                Check(on.shown == size->made && on.shown.width <= 2 * on.drawn.width && on.shown.height <= 2 * on.drawn.height, "DLSS makes the same size of it");
                Check(std::abs(2 * on.drawn_left + on.drawn.width - 2 * as_before.drawn_left - as_before.drawn.width) <= 26 && std::abs(2 * on.drawn_top + on.drawn.height - 2 * as_before.drawn_top - as_before.drawn.height) <= 26 &&
                          on.drawn_left >= eye.drawn_left && on.drawn_left + on.drawn.width <= eye.drawn_left + eye.drawn.width, "around the same place, in the eye");
                if (percent < 80) continue;
                const auto off = [](int start, int length, int made, int whole, int pixels) {
                    const double each = static_cast<double>(pixels) / whole, first = start * each - (made - length * each) / 2;
                    return std::array{std::abs(first - std::round(first)), std::abs(length * each - made)};
                };
                const auto x = off(on.drawn_left - eye.drawn_left, on.drawn.width, on.shown.width, eye.drawn.width, image.width), y = off(on.drawn_top - eye.drawn_top, on.drawn.height, on.shown.height, eye.drawn.height, image.height);
                Check(x[0] < .26 && y[0] < .26 && x[1] < 1 && y[1] < 1, "each pixel on one of the image");
            }
        }
    }
    std::vector<std::uint32_t> viewports{0, 1};  // of the eyes
    for (std::uint32_t number = 0; number <= kWholeNumber; ++number)
        for (const auto eye : {Eye::Right, Eye::Left}) {
            const auto viewport = MiddleViewport(eye, number);
            for (const auto taken : viewports) Check(viewport != taken, "no two share a history");
            viewports.push_back(viewport);
        }
}

// The whole of each eye may go through once more, in place of its middle.
void TheWholeOfAnEye() {
    const auto drawn_at = [](Size shown, float part) {
        const float scale = decima::SnapEyeScale(part, shown.width, shown.height);
        return Size{decima::DrawnLength(shown.width, scale), decima::DrawnLength(shown.height, scale)};
    };
    constexpr Size headset{3584, 2016};
    for (int percent = 80; percent <= 100; ++percent) {
        const auto drawn = drawn_at(headset, static_cast<float>(percent) / 100);
        const auto whole = WholeSizeOf(drawn, headset);
        Check(whole == MiddleSize{5, {2688, 3024}} && WholeEye(*whole) && !WholeEye(*MiddleSizeOf(drawn, headset)), "half as many pixels again at every share that is drawn, so that DLSS is made once");
        for (const auto eye : {Eye::Left, Eye::Right}) {
            const auto tile = TileOf(drawn, headset, eye), part = PartOf(tile, {.3f, .9f}, *whole);
            Check(part.drawn_left == tile.drawn_left && part.drawn_top == 0 && part.drawn == tile.drawn && part.shown == whole->made, "it is all of the eye, wherever he looks");
            Check(part.shown.width <= 2 * part.drawn.width && part.shown.height <= 2 * part.drawn.height, "and no more than DLSS takes");
            const auto middle = *MiddleSizeOf(drawn, headset);
            const auto same = PartOf(tile, {.45f, .5f}, middle), today = MiddleOf(tile, {.45f, .5f}, middle.made);
            Check(same.drawn_left == today.drawn_left && same.drawn_top == today.drawn_top && same.drawn == today.drawn && same.shown == today.shown, "the middle is today's");
            Constants constants{};
            Put(&constants, 0x140, std::array{0.25f, -0.375f});
            Put(&constants, 0x148, std::array{-1.f, 0.5f});
            const auto mine = OfMiddle(constants, tile.drawn, part.drawn, false);
            Check(!std::memcmp(&mine, &constants, sizeof mine), "DLSS is told the same step and shift of the whole eye, however large it makes it");
        }
    }
    Check(!WholeSizeOf(drawn_at(headset, .7f), headset), "nothing that is more than twice what was drawn");
    Check(!WholeSizeOf({}, headset) && !WholeSizeOf(headset, {}), "nor of nothing");
}

void ConstantsOfAnEye() {
    Constants whole{};
    Put(&whole, 0x140, std::array{0.25f, -0.375f});
    Put(&whole, 0x148, std::array{-0.5f, 0.5f});
    const auto left = Of(whole, Eye::Left, kDrawn, false), right = Of(whole, Eye::Right, kDrawn, true);
    Check(left.bytes == whole.bytes, "the left eye moves as the game says");
    Check(Get<std::array<float, 2>>(&right, 0x148) == std::array{-1.f, 0.5f}, "the record of the right eye is twice as wide, and as high");
    Check(Get<std::array<float, 2>>(&right, 0x140) == std::array{0.25f, -0.375f}, "both eyes have one jitter");
    Check(Get<std::uint8_t>(&right, 0x19B) == 1 && Get<std::uint8_t>(&left, 0x19B) == 0, "a restart is asked for by itself");

    constexpr Size uneven_drawn{2071, 864};
    const auto uneven = Of(whole, Eye::Right, uneven_drawn, false);
    const auto uneven_right = TileOf(uneven_drawn, kShown, Eye::Right);
    const auto right_x = Get<float>(&uneven, 0x148);
    const float drawn_motion = right_x * static_cast<float>(uneven_right.drawn.width);
    const float expected_motion = -0.5f * static_cast<float>(uneven_drawn.width);
    Check(std::abs(drawn_motion - expected_motion) < 0.001f,
          "the right motion scale uses the actual width of an uneven split");

    std::vector<std::byte> app(0x1200);
    Check(!Restarted(app.data()) && !Restarted(nullptr), "no restart");
    app[0x11DB] = std::byte{1};
    Check(Restarted(app.data()), "the game's own wish for a restart is seen, so the second eye restarts too");
}

void Shift(void* record, const float* offset) { Put(record, 0, std::array{offset[0], offset[1]}); }

void JitterInPixels() {
    decima::EyeRecords eyes{};
    Put(eyes.records[0].bytes.data(), 0x200, std::array{0, 0, 2064, 864});
    Put(eyes.records[1].bytes.data(), 0x200, std::array{0, 0, 1032, 864});
    Check(DrawnSize(eyes) == kDrawn, "the right eye's record spans both eyes");
    Check(JitterEyes(eyes, {0.25f, -0.5f}, Shift), "shift both");
    const auto right = Get<std::array<float, 2>>(eyes.records[0].bytes.data(), 0), left = Get<std::array<float, 2>>(eyes.records[1].bytes.data(), 0);
    const auto close = [](float a, float b) { return std::abs(a - b) < 1e-6f; };
    Check(close(right[0] * 2064 / 2, 0.25f) && close(left[0] * 1032 / 2, 0.25f), "as many pixels to the right in both");
    Check(close(right[1] * 864 / 2, 0.5f) && right[1] == left[1], "and up, where clip space points the other way");
    Put(eyes.records[1].bytes.data(), 0x200, std::array{0, 0, 0, 864});
    const auto before = eyes.records[0].bytes;
    Check(!JitterEyes(eyes, {0.5f, -0.25f}, Shift), "refuse an eye without a size");
    Check(eyes.records[0].bytes == before, "a rejected pair does not jitter the valid eye");

    std::vector<std::byte> renderer(0x100), temporal(0x600);
    Check(!ReadJitter(renderer.data()) && !ReadJitter(nullptr), "nothing to read");
    Put(renderer.data(), 0xB0, temporal.data());
    Put(temporal.data(), 0x5D0, std::array{-0.25f, 0.4f});
    Check(ReadJitter(renderer.data()) == std::array{-0.25f, 0.4f}, "the jitter of the game's own view");
    Put(temporal.data(), 0x5D0, std::array{std::nanf(""), 0.4f});
    Check(!ReadJitter(renderer.data()), "refuse what is no number");
    Put(temporal.data(), 0x5D0, std::array{0.1f, 3.f});
    Check(!ReadJitter(renderer.data()), "or is more than a pixel");
}

void PartialOptionWrite(std::byte* game) {
    // Only this fixture's private pages. Keep antialiasing on the first, the method on the second.
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const std::size_t page = system.dwPageSize;
    auto* memory = static_cast<std::byte*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Check(memory && page > 0x8A0, "a private two-page app");
    auto* app = memory + page - 0x8A0;
    constexpr std::size_t kAA = 0x808 + 0x8C, kMethod = 0x808 + 0xC4;
    Put(game, 0xA1BB550, app);
    Put(app, 0, game + 0x3223D30);
    Put(app, kAA, 3);
    Put(app, kMethod, 2);
    DWORD saved = 0;
    Check(VirtualProtect(memory + page, page, PAGE_READONLY, &saved) != 0, "only the second field is read-only");
    Check(!SwapOptions(game, kDlss) && Get<int>(app, kAA) == 3 && Get<int>(app, kMethod) == 2,
          "a refused second option rolls back antialiasing for DLSS");
    Check(!SwapOptions(game, {5, 0}) && Get<int>(app, kAA) == 3 && Get<int>(app, kMethod) == 2,
          "a refused second option rolls back antialiasing for FSR");
    auto first_only = SwapOptions(game, {4, 2});
    Check(first_only && first_only->before == Options{3, 2} && RestoreOptions(game, first_only) && Get<int>(app, kAA) == 3,
          "an unchanged method needs no write in either direction");
    Check(VirtualProtect(memory, page, PAGE_READONLY, &saved) != 0, "both fields are read-only");
    auto untouched = SwapOptions(game, {3, 2});
    Check(untouched && RestoreOptions(nullptr, untouched) && !untouched, "an unchanged profile needs no write or restoration");
    Check(VirtualProtect(memory + page, page, PAGE_READWRITE, &saved) != 0, "only the first field is read-only");
    auto second_only = SwapOptions(game, {3, 0});
    Check(second_only && RestoreOptions(game, second_only) && Get<int>(app, kMethod) == 2, "an unchanged first field needs no write");
    Check(VirtualProtect(memory, page, PAGE_READWRITE, &saved) != 0, "both fields are writable");
    auto borrowed = SwapOptions(game, kDlss);
    Check(borrowed && VirtualProtect(memory + page, page, PAGE_READONLY, &saved) != 0, "method becomes unavailable on exit");
    Check(!RestoreOptions(game, borrowed) && !borrowed && Get<int>(app, kAA) == 4 && Get<int>(app, kMethod) == 0,
          "a partial restoration rolls back on the same callback and retains no delayed work");
    Check(VirtualProtect(memory + page, page, PAGE_READWRITE, &saved) != 0, "the app is writable again");
    Check(RestoreOptions(game, borrowed) && Get<int>(app, kAA) == 4 && Get<int>(app, kMethod) == 0,
          "a later callback does not restore the earlier run");
    Check(VirtualFree(memory, 0, MEM_RELEASE) != 0, "release the private pages");
}

void ExternalOptions(std::byte* game) {
    constexpr std::size_t kAA = 0x808 + 0x8C, kMethod = 0x808 + 0xC4;
    for (const auto target : {kDlss, Options{5, 0}}) {
        std::vector<std::byte> app(0x1000);
        Put(game, 0xA1BB550, app.data());
        Put(app.data(), 0, game + 0x3223D30);
        Put(app.data(), kAA, 3);
        Put(app.data(), kMethod, 2);
        const auto original = app;
        for (const auto field : {kAA, kMethod}) {
            app = original;
            Put(game, 0xA1BB550, app.data());
            auto borrowed = SwapOptions(game, target);
            Put(app.data(), field, 1);  // a different choice made while a pair was running
            const auto chosen = app;
            Check(borrowed && !RestoreOptions(game, borrowed) && !borrowed && app == chosen,
                  "a change in either field preserves the user's entire choice");
        }
        app = original;
        Put(game, 0xA1BB550, app.data());
        auto borrowed = SwapOptions(game, target);
        auto another = app;
        const auto active = app;
        Put(game, 0xA1BB550, another.data());
        Check(borrowed && !RestoreOptions(game, borrowed) && !borrowed && another == active && app == active,
              "never write a different app with the same settings");
        Put(game, 0xA1BB550, app.data());
        Check(RestoreOptions(game, borrowed) && app == active, "the former app does not inherit a delayed restoration");
        auto unchanged = SwapOptions(game, target);
        Put(app.data(), kMethod, 1);
        Check(unchanged && RestoreOptions(game, unchanged) && !unchanged && Get<int>(app.data(), kMethod) == 1,
              "a run which changed nothing cannot undo someone else's change");
    }
}

void NativePicoAtApply(std::byte* game, std::vector<std::byte>& app, std::byte& dlss) {
    decima::fsr::Selection player;
    player.PlayerGraphicsReady(true);
    Check(player.Begin({0x10DE, 7, true}), "a verified GeForce");
    NativeInput input;
    constexpr auto active = 0x808, queued = 0x910, pending = 0xA5A;
    const auto original = app;
    std::memcpy(app.data() + queued, app.data() + active, queued - active);
    const auto idle = app;
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::None && app == idle, "no unsolicited display changes");
    app[pending] = std::byte{1};
    const auto pico = app;
    Check(input.Prepare(nullptr, app.data(), player) == NativeInput::Change::None && input.Prepare(game, app.data() + 8, player) == NativeInput::Change::None && app == pico,
          "only the game's current app may apply the queued settings");
    dlss = std::byte{};
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::None && app == pico, "a missing DLSS backend keeps the normal request");
    dlss = std::byte{1};
    for (const int field : {0x8C, 0xC4, 0xC8, 0x50, 0x100}) {
        Put(app.data(), queued + field, field == 0xC8 || field == 0x100 ? 99 : 2);
        const auto other = app;
        Check(input.Prepare(game, app.data(), player) == NativeInput::Change::None && app == other, "leave unrelated or conflicting graphics requests alone");
        std::memcpy(app.data(), pico.data(), pico.size());
    }
    auto expected = app;
    Put(expected.data(), queued + 0xC4, 0);
    // The player may have picked PICO from a different active profile. Only
    // the queued profile decides whether the game should rebuild at native size.
    Put(app.data(), active + 0xC4, 2);
    auto switching = app;
    Put(switching.data(), queued + 0xC4, 0);
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::PicoQuality && app == switching,
          "a different active method stays untouched while applying a PICO request");
    std::memcpy(app.data(), pico.data(), pico.size());
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::PicoQuality && app == expected && CanReplacePico(game),
          "leave the old PICO profile intact so the game sees the change and reallocates its targets");
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::None && app == expected, "native input needs no further edit");
    std::memcpy(app.data() + active, app.data() + queued, queued - active);
    app[pending] = std::byte{};
    const auto native = app;
    auto eyes = SwapOptions(game, kDlss, Options{3, 0});
    Check(eyes && Asked(game) && RestoreOptions(game, eyes) && app == native,
          "normal stereo can take and return the native profile after the game applies it");
    std::memcpy(app.data(), original.data(), original.size());
}

void RadeonPicoAtApply(std::byte* game) {
    namespace fsr = decima::fsr;
    NativeInput input;
    constexpr auto active = 0x808, queued = 0x910, pending = 0xA5A;
    std::array<std::byte, 0x1000> app{};
    std::array<std::byte, 0xB0> card{};
    Put(game, 0xA1BB550, app.data());
    Put(game, 0xA1BB630, card.data());
    Put(app.data(), 0, game + 0x3223D30);
    for (const auto base : {active, queued}) {
        Put(app.data(), base + 0x8C, 3);
        Put(app.data(), base + 0xC4, 1);
        Put(app.data(), base + 0xC8, 3);
    }
    app[pending] = std::byte{1};
    card[0x0B] = std::byte{1};
    const auto request = app;
    auto& player = fsr::selection;
    const auto unchanged = [&] {
        const auto before = app;
        return input.Prepare(game, app.data(), player) == NativeInput::Change::None && app == before;
    };
    Check(unchanged(), "the development session must not change PICO");
    player.PlayerGraphicsReady(true);
    Check(unchanged(), "do not guess the vendor from FSR availability");
    card[0x0A] = std::byte{1};
    Check(!CanReplacePico(game) && !SwapOptions(game, kDlss, kPico) && app == request,
          "DLSS availability alone cannot authorize the fallback before the Player verifies its adapter");
    card[0x0A] = std::byte{};
    Check(player.Begin({0x1002, 42, true, true, true, true, true, 42}) && RadeonReady(game),
          "protected Radeon with FSR and no DLSS");
    player.PlayerGraphicsReady(false);
    Check(unchanged(), "an unprotected Radeon cannot change the pending method");
    Check(!SwapOptions(game, fsr::kFsr) && app == request, "losing protection vetoes the active FSR swap too");
    player.PlayerGraphicsReady(true);
    for (const auto at : {0x0A, 0x0B, 0xA8}) {
        card[at] ^= std::byte{1};
        Check(unchanged(), "DLSS, missing FSR or an active direct context veto the Radeon change");
        card[at] ^= std::byte{1};
    }
    for (const auto at : {active + 0x100, queued + 0x100, queued + 0x50, queued + 0xC8, queued + 0xC4, queued + 0x8C, pending}) {
        const auto previous = app;
        if (at == pending) app[at] = std::byte{0xFF};
        else Put(app.data(), at, 0xFFFFFFFFu);
        Check(unchanged(), "Radeon requires a recognized request, idle generation and valid pending flag");
        app = previous;
    }
    Check(!CanReplacePico(game), "the reduced PICO buffers are never a Radeon fallback");
    auto expected = request;
    Put(expected.data(), queued + 0xC4, 0);
    Check(input.Prepare(game, app.data(), player) == NativeInput::Change::PicoQuality && app == expected,
          "Radeon also needs the game to recreate native buffers before FSR");
    std::memcpy(app.data() + active, app.data() + queued, queued - active);
    app[pending] = std::byte{};
    const auto native = app;
    auto eyes = SwapOptions(game, fsr::kFsr, Options{3, 0});
    Check(eyes && Asked(game) && FsrOnly(game), "the native profile can be borrowed by FSR");
    player.PlayerGraphicsReady(false);
    Check(!Asked(game) && !FsrOnly(game) && RestoreOptions(game, eyes) && app == native,
          "losing protection stops FSR but never prevents returning its last profile");
    player.PlayerGraphicsReady(true);
    app = request;
    Check(!player.CheckPresent(43) && unchanged(), "a failed Radeon session cannot change PICO on a later apply");
}

void OptionsComeBack() {
    auto* game = static_cast<std::byte*>(VirtualAlloc(nullptr, 0xA200000, MEM_RESERVE, PAGE_NOACCESS));
    Check(game && VirtualAlloc(game + 0xA1BB000, 0x1000, MEM_COMMIT, PAGE_READWRITE), "a stand-in for the executable");
    std::vector<std::byte> app(0x1000);
    Put(game, 0xA1BB550, app.data());
    Put(app.data(), 0x808 + 0x8C, 3);
    Put(app.data(), 0x808 + 0xC4, 2);
    const auto before = app;
    Check(!SwapOptions(game, kDlss) && app == before, "refuse an object that is not the game's app");
    Put(app.data(), 0, game + 0x3223D30);
    auto change = SwapOptions(game, kDlss);
    Check(change && change->before == Options{3, 2}, "say what the options were");
    Check(Get<int>(app.data(), 0x808 + 0x8C) == 4 && Get<int>(app.data(), 0x808 + 0xC4) == 0, "ask for DLSS at the size that is drawn");
    Check(RestoreOptions(game, change) && !change && Get<int>(app.data(), 0x808 + 0x8C) == 3 && Get<int>(app.data(), 0x808 + 0xC4) == 2, "and back");

    std::array<std::byte, 0x10> card{};
    Put(game, 0xA1BB630, card.data());
    card[0x0A] = std::byte{1};
    Check(!Asked(game), "nobody asks for DLSS with the player's own options");
    const auto other = app;
    Check(!CanReplacePico(game) && !SwapOptions(game, kDlss, kPico) && app == other,
          "the game changed the method before the PICO handoff");
    Put(app.data(), 0x808 + 0xC4, 1);
    Check(!CanReplacePico(game), "an unknown PICO preset has no tested buffer size");
    Put(app.data(), 0x808 + 0xC8, 3);
    Put(app.data(), 0x808 + 0x50, 60);
    Check(!CanReplacePico(game), "the game is set to use dynamic resolution");
    Put(app.data(), 0x808 + 0x50, 0);
    const auto pico = app;
    Check(CanReplacePico(game) && !CanReplacePico(nullptr), "the game confirms PICO and a DLSS card");
    NativePicoAtApply(game, app, card[0x0A]);
    auto eyes = SwapOptions(game, kDlss, kPico);
    Check(eyes && Asked(game) && RestoreOptions(game, eyes) && app == pico, "the eyes return the exact PICO options");
    card[0x0A] = std::byte{};
    Check(!CanReplacePico(game), "PICO needs per-eye DLSS to take over");
    card[0x0A] = std::byte{1};
    Put(app.data(), 0x808 + 0x100, 1);
    Check(!CanReplacePico(game), "decline a handoff while the game generates its own frames");
    Put(app.data(), 0x808 + 0x100, 0);
    SwapOptions(game, kDlss);
    Check(Asked(game), "a mod that can use DLSS asks through them");
    card[0x0A] = std::byte{};
    Check(!Asked(game) && !Asked(nullptr), "on a card that has it");

    Put(app.data(), 0x808 + 0x8C, 7);
    Check(!SwapOptions(game, kDlss) && Get<int>(app.data(), 0x808 + 0x8C) == 7, "refuse options that the game does not have");
    Check(!SwapOptions(nullptr, kDlss), "refuse what cannot be read");
    ExternalOptions(game);
    PartialOptionWrite(game);
    RadeonPicoAtApply(game);
    VirtualFree(game, 0, MEM_RELEASE);
}

}  // namespace

int main() {
    {
        decima::sky::Stereo current{54,{}};
        Constants a{},b{};
        for (int i=0;i<2;++i) {
            auto& eye=current.eyes[i];
            eye.viewport={0,0,(i+1)*920,1040};
            auto& f=eye.camera.frustum;
            f.axis_forward={0,1,0};
            f.axis_up={0,0,1};
            auto& p=eye.camera.camera_to_projected;
            p[0]=i?.5f:1.f; p[7]=1; p[10]=1; p[4]=i?.5f:0.f; p[13]=-.1f;
            auto& cs=i?b:a;
            Put(cs.bytes.data(),0x148,std::array<float,2>{i?-1.f:-.5f,.5f});
            Put(cs.bytes.data(),0x198,std::array<unsigned char,7>{1,1,0,0,0,0,1});
        }
        const auto get=[&](const decima::sky::Stereo& prev){return Between(prev,current,{1840,1040},a,b);};
        auto old=current;
        Check(!get(old),"a repeated record cannot stand in for sky history");
        --old.serial;
        auto warp=get(old);
        Check(warp && warp->rows[2]==0 && warp->rows[14]==0, "the right atlas offset cancels on a stationary pair");
        Check(std::abs(warp->views[0].near_plane-.05f)<1.e-6f && std::abs(warp->views[1].near_plane-.05f)<1.e-6f, "the depth is half of the projection's near term over the distance");
        for (int i=0;i<2;++i) {
            auto& cam=old.eyes[i].camera;
            cam.camera_to_projected[4]+=.5f/(920.f*(i+1));
            cam.camera_to_projected[6]=.5f/1040.f;
            cam.frustum.position={1,-9,11};
        }
        warp=get(old);
        Check(warp && std::abs(warp->rows[2]-.25f)<.0001f && std::abs(warp->rows[14]-.25f)<.0001f &&
              std::abs(warp->rows[6]+.25f)<.0001f && std::abs(warp->rows[18]+.25f)<.0001f &&
              warp->rows[3]==2*warp->rows[15], "jitter once, different vector units, no positional parallax at infinity");
        // The frame before was drawn into a smaller part of the same targets. Its motion is a part of the picture, so nothing else changes.
        auto smaller=old;
        for (int i=0;i<2;++i) smaller.eyes[i].viewport={0,0,(i+1)*736,832};
        const auto over=get(smaller);
        Check(over && over->rows==warp->rows && over->closer==warp->closer && over->drawn==warp->drawn, "another size of the frame before leads to the same places");
        smaller.eyes[1].viewport={0,0,2*736,1040};
        Check(!get(smaller), "but another shape is another picture");
        smaller=old;
        auto larger=current;
        larger.eyes[0].viewport={0,0,928,1048};
        Check(!Between(smaller,larger,{1840,1040},a,b), "and the size of now is the one that is drawn");
        // The camera went half a metre to the right and one forward. A post four metres ahead and one to the left of where it is now was five
        // ahead and half a metre to the left before.
        auto walked=current;
        --walked.serial;
        for (auto& eye : walked.eyes) eye.camera.frustum.position={-.5,-1,0};
        warp=get(walked);
        for (int i=0;i<2;++i) {
            const auto rows=decima::sky::WholeWay(*warp,i);
            const float x=460-460/4.f, y=520, depth=warp->views[i].near_plane/4;  // (460 pixels to a tangent, the middle at 460)
            std::array<float,3> was{};
            for (int r=0;r<3;++r) was[r]=rows[r*4]*x+rows[r*4+1]*y+rows[r*4+2]+rows[r*4+3]*depth;
            Check(std::abs(was[0]/was[2]-(460-460*.5f/5))<.01f && std::abs(was[1]/was[2]-520)<.01f, "the made pictures know all of the camera's own way");
            // The vectors of one eye that lead past the other one have to know it too.
            warp->older.emplace().tile=i;
            const auto closer=decima::sky::Closer(*warp);
            Check(closer[(1-i)*4]==warp->closer[(1-i)*4], "which the eye beside it does not");
            warp->older.reset();
            for (int r=0;r<3;++r) was[r]=rows[r*4]*x+rows[r*4+1]*y+rows[r*4+2]+closer[i*4+r]*depth;
            Check(std::abs(was[0]/was[2]-(460-460*.5f/5))<.01f && decima::sky::Closer(*warp)==warp->closer, "and so do the vectors over two frames");
        }
        a.bytes[0x19b]=std::byte{1};
        Check(!get(old),"no reuse on a DLSS history reset");
        a.bytes[0x19b]=std::byte{};
        old.eyes[0].camera.frustum.axis_forward={1,0,0};
        Check(!get(old),"no projection through a camera cut");
    }
    EachEyeGetsItsPart();
    TagsPointAtTheEye();
    TheMiddleOfAnEye();
    TheWholeOfAnEye();
    TheMiddleKeepsToAFewSizes();
    ConstantsOfAnEye();
    JitterInPixels();
    OptionsComeBack();
}
