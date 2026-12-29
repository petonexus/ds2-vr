#include "ds2/cloud_reach.h"

#include <cstdio>
#include <optional>

#include "decima/clouds.h"
#include "decima/tile_view.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

const live::Host* g_host = nullptr;
const std::atomic<bool>* g_pair_active = nullptr;
const std::atomic<double>* g_own_lens = nullptr;
std::atomic_flag g_told_done{}, g_told_refused{}, g_told_lens{};
thread_local std::optional<decima::clouds::Lens> g_first_pass;  // how the eye sees whose first pass is being drawn on this thread

void OnTraceConstants(live::Original<decima::clouds::TraceConstants>& original, void* state, void* gpu, const void* rect,
                      std::uint32_t frame, std::uint32_t piece, const void* view, void* arg7, void* arg8, void* arg9, char quarter,
                      void* colour, void* attributes, void* block) {
    original(state, gpu, rect, frame, piece, view, arg7, arg8, arg9, quarter, colour, attributes, block);
    if (!g_pair_active->load() || !decima::tiles::IsFirstEye(view)) return;
    const bool done = decima::clouds::TraceWholeSky(state, block);
    if (!(done ? g_told_done : g_told_refused).test_and_set())
        g_host->log(done ? "the clouds are traced past the hands" : "the clouds' constants are not as read: a hand may leave a hole in the left eye's clouds");
}

void OnFirstPass(live::Original<decima::clouds::FirstPass>& original, void* state, void* gpu, const void* view, void* arg4, void* arg5,
                 const void* arg6, float arg7, float arg8, float arg9, const void* arg10) {
    const bool wanted = g_own_lens && g_own_lens->load() != 0 && g_pair_active->load() && decima::tiles::IsFirstEye(view);
    g_first_pass = wanted ? decima::clouds::LensOf(view) : std::nullopt;
    original(state, gpu, view, arg4, arg5, arg6, arg7, arg8, arg9, arg10);
    g_first_pass.reset();
}

void* OnLensMatrix(live::Original<decima::clouds::LensMatrix>& original, void* matrix, float left, float right, float bottom, float top,
                   float nearest, float farthest) {
    const auto own = g_first_pass;
    if (!own || !decima::clouds::IsEvenLens({left, right, bottom, top}, *own, nearest, farthest))
        return original(matrix, left, right, bottom, top, nearest, farthest);
    g_first_pass.reset();
    if (!g_told_lens.test_and_set()) {
        char line[200];
        std::snprintf(line, sizeof line, "the clouds' first pass sees from %.2f to %.2f and from %.2f to %.2f, where the game had %.2f and %.2f to each side",
                      own->left, own->right, own->bottom, own->top, right, top);
        g_host->log(line);
    }
    return original(matrix, own->left, own->right, own->bottom, own->top, nearest, farthest);
}

}  // namespace

void HookCloudReach(const live::Host& host, const std::atomic<bool>& pair_active) {
    g_host = &host;
    g_pair_active = &pair_active;
    g_told_done.clear();
    g_told_refused.clear();
    g_told_lens.clear();
    void* constants = Find(host, decima::clouds::kTraceConstants);
    if (!constants || !live::Hook<OnTraceConstants>::Set(host, constants))
        host.log("the cloud trace is not hooked: a hand may leave a hole in the left eye's clouds");
    g_own_lens = host.value ? host.value("clouds.lens", 0) : nullptr;  // off until it is seen in the game
    void* first_pass = Find(host, decima::clouds::kFirstPass);
    void* lens = Find(host, decima::clouds::kLensMatrix);
    if (!first_pass || !lens || !live::Hook<OnLensMatrix>::Set(host, lens) || !live::Hook<OnFirstPass>::Set(host, first_pass))
        host.log("the clouds' first pass is not hooked: it keeps an even lens");
}

}  // namespace ds2
