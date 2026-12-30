#include "decima/display_size.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

using decima::Size;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

// The game's display settings as far as they are known, and one monitor with its rectangle.
struct Settings {
    alignas(8) std::array<char, 0x108> bytes{};
    Settings(std::uint32_t monitor, Size window, Size fullscreen) {
        Put(decima::kMonitorAt, monitor);
        Put(decima::kWindowAt, window.width);
        Put(decima::kWindowAt + 4, window.height);
        Put(decima::kFullscreenSizeAt, fullscreen.width);
        Put(decima::kFullscreenSizeAt + 4, fullscreen.height);
        bytes[decima::kSquarePixelsAt] = 1;  // the game's own setting
    }
    template <typename T>
    void Put(std::size_t at, T value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
    std::int32_t At(std::size_t at) const {
        std::int32_t value;
        std::memcpy(&value, bytes.data() + at, sizeof value);
        return value;
    }
};

struct Record {
    alignas(8) std::array<char, 0xB0> bytes{};
    explicit Record(std::array<std::int32_t, 4> rect) { std::memcpy(bytes.data() + decima::kMonitorRectAt, rect.data(), sizeof rect); }
    std::array<std::int32_t, 4> Rect() const {
        std::array<std::int32_t, 4> rect;
        std::memcpy(rect.data(), bytes.data() + decima::kMonitorRectAt, sizeof rect);
        return rect;
    }
};

// The service answers the record of any index with the one it has, or with what `broken` says.
struct Service {
    std::array<void*, decima::kMonitorSlot + 1> table{};
    void* table_pointer = table.data();
    static inline void* const* g_record = nullptr;
    static void* const* Get(void*, std::uint32_t) { return g_record; }
    explicit Service(void* const* record) {
        g_record = record;
        table[decima::kMonitorSlot] = reinterpret_cast<void*>(&Get);
    }
    void* self() { return &table_pointer; }
};

constexpr Size kDesktop{3440, 1440}, kAsked{4096, 2304};

void TestGlobal() {
    alignas(8) static std::array<unsigned char, 7> load{0x48, 0x8B, 0x0D};
    static void* global = nullptr;
    const auto displacement = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(&global) -
                                                        reinterpret_cast<std::intptr_t>(load.data() + load.size()));
    std::memcpy(load.data() + 3, &displacement, sizeof displacement);
    Check(decima::GlobalOf(load.data()) == &global, "the load names the game's global");
    Check(decima::GlobalOf(nullptr) == nullptr, "without the load there is no global");
}

// Whatever the game computes inside sees the size asked, and afterwards everything is as it was.
void TestBorrowed() {
    Record record({0, 0, kDesktop.width, kDesktop.height});
    void* const pointer = record.bytes.data();
    Service service(&pointer);
    void* manager = service.self();
    Settings settings(0, kDesktop, kDesktop);
    {
        const decima::SizeAsked borrowed(&manager, settings.bytes.data(), kAsked);
        Check(borrowed.changed(), "a plausible size is asked for");
        Check((record.Rect() == std::array<std::int32_t, 4>{0, 0, kAsked.width, kAsked.height}), "the monitor's rectangle has the size");
        Check(settings.At(decima::kWindowAt) == kAsked.width && settings.At(decima::kWindowAt + 4) == kAsked.height &&
                  settings.At(decima::kFullscreenSizeAt) == kAsked.width && settings.At(decima::kFullscreenSizeAt + 4) == kAsked.height,
              "the window's and the fullscreen sizes have it too");
        Check(settings.bytes[decima::kSquarePixelsAt] == 0, "and the shape is the one asked, not the monitor's");
    }
    Check(settings.bytes[decima::kSquarePixelsAt] == 1, "the correction for the monitor's pixels is back");
    Check((record.Rect() == std::array<std::int32_t, 4>{0, 0, kDesktop.width, kDesktop.height}), "the monitor is put back");
    Check(settings.At(decima::kWindowAt) == kDesktop.width && settings.At(decima::kFullscreenSizeAt + 4) == kDesktop.height,
          "the settings are put back, so that they are saved as they were");
}

// A monitor that does not start at the corner keeps its corner.
void TestCorner() {
    Record record({1920, 0, 1920 + 2560, 1440});
    void* const pointer = record.bytes.data();
    Service service(&pointer);
    void* manager = service.self();
    Settings settings(0, kDesktop, kDesktop);
    const decima::SizeAsked borrowed(&manager, settings.bytes.data(), kAsked);
    Check((record.Rect() == std::array<std::int32_t, 4>{1920, 0, 1920 + kAsked.width, kAsked.height}), "the rectangle grows from its corner");
}

// What is not understood is not touched.
void TestRefused() {
    Record record({0, 0, kDesktop.width, kDesktop.height});
    void* const pointer = record.bytes.data();
    Service service(&pointer);
    void* manager = service.self();
    Settings settings(0, kDesktop, kDesktop);
    const auto untouched = [&] {
        return record.Rect() == std::array<std::int32_t, 4>{0, 0, kDesktop.width, kDesktop.height} &&
               settings.At(decima::kWindowAt) == kDesktop.width && settings.At(decima::kFullscreenSizeAt) == kDesktop.width &&
               settings.bytes[decima::kSquarePixelsAt] == 1;
    };
    for (const Size odd : {Size{0, 0}, Size{100, 100}, Size{4097, 2304}, Size{4096, 2305}, Size{20000, 2304}, Size{-4096, 2304}}) {
        const decima::SizeAsked borrowed(&manager, settings.bytes.data(), odd);
        Check(!borrowed.changed() && untouched(), "a size that is not whole blocks, or not sane, is refused");
    }
    {
        const decima::SizeAsked borrowed(nullptr, settings.bytes.data(), kAsked);
        Check(!borrowed.changed() && untouched(), "without the monitor service nothing is changed");
    }
    {
        const decima::SizeAsked borrowed(&manager, nullptr, kAsked);
        Check(!borrowed.changed(), "without settings nothing is changed");
    }
    {
        void* const none = nullptr;
        Service empty(&none);
        void* gone = empty.self();
        const decima::SizeAsked borrowed(&gone, settings.bytes.data(), kAsked);
        Check(!borrowed.changed() && untouched(), "a monitor without a record is left alone");
    }
    {
        void* const wild = reinterpret_cast<void*>(0x10);  // a record that is not memory
        Service strange(&wild);
        void* odd = strange.self();
        const decima::SizeAsked borrowed(&odd, settings.bytes.data(), kAsked);
        Check(!borrowed.changed() && untouched(), "a record that cannot be read stops at the fault, nothing is written");
    }
    {
        Service lost(reinterpret_cast<void* const*>(0x10));  // an answer that is not memory
        void* gone = lost.self();
        const decima::SizeAsked borrowed(&gone, settings.bytes.data(), kAsked);
        Check(!borrowed.changed() && untouched(), "a monitor service that answers with nothing readable is left alone");
    }
    Record empty_rect({0, 0, 0, 0});
    void* const empty_pointer = empty_rect.bytes.data();
    Service empty_service(&empty_pointer);
    void* empty = empty_service.self();
    const decima::SizeAsked borrowed(&empty, settings.bytes.data(), kAsked);
    Check(!borrowed.changed() && untouched(), "a monitor with no area is not the one the game means");
}

void TestPlausible() {
    Check(decima::PlausibleSize({4096, 2304}) && decima::PlausibleSize({4128, 2208}) && decima::PlausibleSize({2560, 1440}),
          "the sizes of a pair of eyes are fine");
    Check(!decima::PlausibleSize({4104, 2304}), "half a block is not");
}

void TestRead() {
    alignas(8) std::array<char, 0x240> swapchain{};
    const std::int32_t game[2]{4096, 2304}, native[2]{4096, 2304};
    std::memcpy(swapchain.data() + decima::kGameSizeAt, game, sizeof game);
    std::memcpy(swapchain.data() + decima::kSwapChainSizeAt, native, sizeof native);
    const auto sizes = decima::ReadSizes(swapchain.data());
    Check(sizes && sizes->game == Size{4096, 2304} && sizes->swapchain == Size{4096, 2304}, "the swapchain's two sizes are read");
    Check(!decima::ReadSizes(nullptr) && !decima::ReadSizes(reinterpret_cast<void*>(0x10)), "no swapchain, nothing read");

}

// The game applies its display settings when its flag is set, and clears it itself.
void TestApply() {
    static std::array<char, decima::kPendingChangeAt + 8> app{};
    Check(!decima::ApplyPending(app.data()) && decima::ApplyIdle(app.data()), "nothing is pending in a game at rest");
    Check(!decima::ApplyIdle(nullptr) && !decima::ApplyIdle(reinterpret_cast<void*>(0x10)),
          "a missing or unreadable display state does not confirm a stable size");
    Check(decima::AskForApply(app.data()) && decima::ApplyPending(app.data()), "asking sets the byte the game's tick looks at");
    Check(!decima::ApplyIdle(app.data()), "no stereo handoff while applying a size");
    Check(app[decima::kPendingChangeAt] == 1 && app[decima::kPendingChangeAt - 1] == 0 && app[decima::kPendingChangeAt + 1] == 0,
          "and nothing around it");
    app[decima::kPendingChangeAt] = 0;
    Check(!decima::ApplyPending(app.data()), "the game clears it when it has applied");
    Check(!decima::AskForApply(nullptr) && !decima::AskForApply(reinterpret_cast<void*>(0x10)) && !decima::ApplyPending(nullptr),
          "no app, or one that cannot be written, is left alone");
}

// The bytes that find the game's own code also hold where it reads, so a game that moves them is not touched.
void TestSignaturesHoldTheLayout() {
    const auto spelled = [](std::size_t offset) {
        char text[16];
        std::snprintf(text, sizeof text, "%02X %02X 00 00", static_cast<unsigned>(offset & 0xFF), static_cast<unsigned>(offset >> 8));
        return std::string(text);
    };
    const auto has = [](const decima::Signature& signature, const std::string& piece) {
        return std::string(signature.pattern).find(piece) != std::string::npos;
    };
    Check(has(decima::kMonitorsLoad, "8B 52 04"), "the monitor number is at +4 of the settings");
    Check(has(decima::kAppLoad, spelled(0x338)) && has(decima::kAppLoad, spelled(decima::kSwapChainSizeAt - 8)),
          "the native size block starts eight bytes before the size");
    Check(decima::kSwapChainSizeAt - 8 == 0x174 && decima::kGameSizeAt - 8 == 0x114, "the two blocks are where the game's accessors put them");
}

}  // namespace

int main() {
    TestGlobal();
    TestBorrowed();
    TestCorner();
    TestRefused();
    TestPlausible();
    TestRead();
    TestApply();
    TestSignaturesHoldTheLayout();
    return 0;
}
