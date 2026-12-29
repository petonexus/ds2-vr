// The line that names what the game changed of the renderer under a pair.
#include "ds2/profile_watch.h"

#include <cstdlib>

namespace {

using ds2::ProfileWatch;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "profile watch: %s\n", why);
    std::exit(1);
}

constexpr decima::RenderSettings kPair{8, false, 0.5f, {0, 1}};

}  // namespace

int main() {
    ProfileWatch watch;
    watch.Look(kPair, kPair, true);
    watch.Look({}, kPair, true);
    watch.Look(kPair, {}, false);
    Check(watch.Take().empty() && !watch.count(), "nothing to tell of settings that stay, or that cannot be read");
    watch.Look(kPair, decima::RenderSettings{8, false, 0.5f, {0, 3}}, true);
    Check(watch.Take() == "VR: renderer change #1 under a pair: second view 1 to 3, taken back" && watch.Take().empty(), "told once");
    watch.Look(kPair, decima::RenderSettings{0, true, 1.0f, {2, 0}}, false);
    Check(watch.Take() == "VR: renderer change #2 under a pair: anti-aliasing 8 to 0, dynamic resolution 0 to 1, scale 0.5 to 1, first view 0 to 2, "
                          "second view 1 to 0, the pair ended", "every setting by its name");
    watch.Look(kPair, kPair, false);
    Check(watch.Take() == "VR: renderer change #3 under a pair: none, the host refused, the pair ended", "a refusal without a change is told apart");
    for (std::uint64_t n = 3; n < ProfileWatch::kTold; ++n) watch.Look(kPair, kPair, false);
    Check(!watch.Take().empty(), "the last one told");
    watch.Look(kPair, kPair, false);
    Check(watch.Take().empty() && watch.count() == ProfileWatch::kTold + 1, "the rest are only counted");
}
