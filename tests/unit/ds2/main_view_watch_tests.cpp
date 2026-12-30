// A fresh first-person context is separate from the renderer route tested at the camera builder.
#include "ds2/main_view_watch.h"

#include <cstdio>
#include <cstdlib>
#include <type_traits>

namespace {

using ds2::MainViewSample;
using ds2::MainViewWatch;
static_assert(std::is_trivially_copyable_v<MainViewSample>);

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "main view watch: %s\n", why);
    std::exit(1);
}

void Refusal(const MainViewSample& sample, const char* detail) {
    MainViewWatch watch;
    Check(!watch.Accept(sample), "the camera is still refused");
    const auto lost = watch.Take();
    Check(lost && lost->Describe().find(detail) != std::string::npos && !watch.Take(), detail);
}

}  // namespace

int main() {
    MainViewWatch watch;
    constexpr MainViewSample fresh{true, 500, true, 0, {}};
    constexpr MainViewSample stale{true, 501, true, 0, 0};
    Check(watch.Accept({true, 0, true, 0, 12}) && watch.Accept(fresh) && !watch.Take(), "0 through 500 ms are valid");
    Check(!watch.Accept(stale) && !watch.Accept({false, {}, {}, -1, 1}) && watch.Accept(fresh),
          "a later refusal and recovery need not wait for the poll");
    const auto first = watch.Take();
    Check(first && first->Describe() == "VR: main view refused: frustum=ok, renderer route=501 ms (stale), head route=same thread, "
                                       "producer=0, pairs submitted=0" && !watch.Take(),
          "report the first refusal once, before the first pair");

    Refusal({false, 0, true, 0, {}}, "frustum=missing");
    Refusal({true, {}, true, 0, {}}, "renderer route=missing");
    Refusal({true, 0, {}, 0, {}}, "head route=missing");
    Refusal({true, 0, false, 0, {}}, "head route=different thread");
    Refusal({true, 500, true, -1, {}}, "producer=-1, pairs submitted=no request");
    Refusal({false, 617, false, 2, 11}, "frustum=missing, renderer route=617 ms (stale), head route=different thread, "
                                        "producer=2, pairs submitted=11");

    for (unsigned i = 1; i < MainViewWatch::kTold; ++i)
        Check(!watch.Accept(stale) && watch.Take(), "report up to the limit");
    Check(!watch.Accept(stale) && !watch.Take() && watch.Accept(fresh), "the limit affects only reporting");
}
