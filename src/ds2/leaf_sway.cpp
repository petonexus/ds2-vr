// SPDX-License-Identifier: GPL-3.0-only
#include "ds2/leaf_sway.h"

#include <cstdio>
#include <cstring>

#include "decima/leaf_sway.h"
#include "decima/tile_view.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

using namespace decima::leaf;

const std::atomic<bool>* g_pair_active = nullptr;
const std::atomic<double>* g_own = nullptr;  // 0: as the game does it, for a trial to compare
void (*g_log)(const char* line) = nullptr;
Place* g_place = nullptr;
Shapes g_shapes;
std::atomic<std::uint32_t> g_frame{0}, g_counted{0};  // the frame, and how many since the second eye's plants were last told apart

bool Own() { return *g_pair_active && g_own->load(std::memory_order_relaxed) != 0; }

// One line, some seconds after the pair starts or a trial changes the way: how many plants of the second eye have a place.
void Count(std::uint32_t frame) {
    if (g_frame.exchange(frame) == frame) return;
    if (!Own()) {
        g_counted = 0;
        return;
    }
    const auto counted = ++g_counted;
    if (counted == 1) g_shapes.Take();
    if (counted != 300) return;
    const auto sum = g_shapes.Take();
    char line[240];
    std::snprintf(line, sizeof line, "leaves: in 300 frames %u plants of the second eye had a place, %u none, %u found no room; the game asks for %u of %u;"
                  " %u drawn before they were collected",
                  sum.bent, sum.still, sum.full, sum.asked, sum.room, sum.late);
    g_log(line);
}

struct Drawn {
    const void* view = nullptr;
    const void* item = nullptr;
    const void* binding = nullptr;
};
thread_local Drawn g_drawn{};  // the mesh this thread draws for the second eye

void OnCollect(live::Original<Collect>& original, void* ring, void* chunks, void* item, std::uint32_t frame, std::int32_t view,
               const void* counts) {
    original(ring, chunks, item, frame, view, counts);
    if (view != 0 || !item) return;
    Count(frame);
    if (Own()) g_shapes.Collected(ring, item, frame, counts, g_place);
}

void OnDraw(live::Original<Draw>& original, void* gpu, const void* view, void* binding, const void* item, void* words,
            const void* arguments, std::uintptr_t reserved, const void* counts) {
    const auto outer = g_drawn;
    g_drawn = binding && Own() && decima::tiles::IsSecondEye(view) ? Drawn{view, item, binding} : Drawn{};
    original(gpu, view, binding, item, words, arguments, reserved, counts);
    g_drawn = outer;
}

void OnConstants(live::Original<Constants>& original, void* destination, const void* layout, const void* shader, void* words,
                 const void* span, std::uint32_t source, std::uintptr_t scratch) {
    if (source == kNone && g_drawn.item) {
        const void* item = nullptr;
        std::uint32_t meshes = 0;
        std::memcpy(&item, span, sizeof item);
        std::memcpy(&meshes, static_cast<const std::byte*>(span) + sizeof item, sizeof meshes);
        if (meshes == 1 && item == g_drawn.item && Shapes::Bends(item)) {
            std::uint32_t frame;
            std::memcpy(&frame, static_cast<const std::byte*>(g_drawn.view) + kViewFrame, sizeof frame);
            const auto shape = g_shapes.Second(item, frame, Shapes::Writes(g_drawn.binding));
            if (shape.kind == Shape::Words) {
                std::memcpy(static_cast<std::byte*>(words) + kWordNow, &shape.now, sizeof shape.now);
                std::memcpy(static_cast<std::byte*>(words) + kWordBefore, &shape.before, sizeof shape.before);
                source = kAsWritten;
            }
        }
    }
    original(destination, layout, shader, words, span, source, scratch);
}

}  // namespace

bool HookLeafSway(const live::Host& host, const std::atomic<bool>& pair_active) {
    void* collect = Find(host, kCollect);
    void* draw = Find(host, kDraw);
    void* constants = Find(host, kConstants);
    void* place = Find(host, kPlace);
    if (!collect || !draw || !constants || !place) return false;
    g_pair_active = &pair_active;
    g_own = host.value("leaves.own", 1);
    g_log = host.log;
    g_place = reinterpret_cast<Place*>(place);
    return live::Hook<OnConstants>::Set(host, constants) && live::Hook<OnDraw>::Set(host, draw) && live::Hook<OnCollect>::Set(host, collect);
}

}  // namespace ds2
