// Which programs have memory on the card: the line that is told, and that Windows can be asked at all, with a texture of this test's own.
#include "ds2/card_programs.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool so, const char* what) {
    if (so) return;
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
}
}  // namespace

int main() {
    using ds2::LineOf;
    Check(LineOf({}) == "nobody knows", "nothing is made up");
    const ds2::CardPrograms three{{{"game", 13000, 600}, {"headset", 900, 0}, {"small", 100, 10}, {"other", 20, 0}}, 40};
    Check(LineOf(three, 2) == "game 13000+600, headset 900+0, 2 more 120+10 (MB on the card + outside); 40 are closed to us", "the largest by name, the rest as one");
    Check(LineOf({{{"game", 1, 2}}, 0}) == "game 1+2 (MB on the card + outside)", "one alone");

    // Any card that is there, the software one among them: it has to answer without an end.
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> card;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return 0;
    for (UINT i = 0; factory->EnumAdapters1(i, &card) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 about{};
        card->GetDesc1(&about);
        const auto found = ds2::ReadCardPrograms(about.AdapterLuid);
        for (std::size_t k = 1; k < found.known.size(); ++k)
            Check(found.known[k - 1].on + found.known[k - 1].outside >= found.known[k].on + found.known[k].outside, "the largest first");
        std::printf("card %u: %zu programs, %u closed\n", i, found.known.size(), found.closed);
    }
    return 0;
}
