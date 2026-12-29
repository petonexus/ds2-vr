// What each step of a list takes on the card, told once enough lists have run. Software D3D12: no graphics card needed.
#include "render/card_steps.h"

#include <cstdio>

#include "region_bench.h"

namespace {

using bench::Check;

// The number at `place` of a step: 0 the low tenth, 1 the median, 2 how often. -1: the step is not there.
int Of(const std::string& json, const std::string& step, int place) {
    auto at = json.find("\"" + step + "\":[");
    if (at == std::string::npos) return -1;
    at = json.find('[', at) + 1;
    for (; place > 0; --place) at = json.find(',', at) + 1;
    return std::stoi(json.substr(at));
}

}  // namespace

int main() {
    bench::Gpu gpu;
    constexpr UINT kWindow = 10;
    render::CardSteps steps(kWindow);
    const auto large = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2048, 2048, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto to = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 2048, 2048, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);

    steps.Mark("nothing");
    steps.End();
    Check(steps.Json() == "{}", "marks without a list are nothing");
    const auto run = [&](UINT lists) {
        for (UINT i = 0; i < lists; ++i) {
            steps.Begin(gpu.list.Get());
            for (int k = 0; k < 4; ++k) gpu.list->CopyResource(to.Get(), large.Get());
            steps.Mark("copies");
            steps.Mark("nothing");
            if (i % 2 == 0) gpu.list->CopyResource(to.Get(), large.Get());
            if (i % 2 == 0) steps.Mark("now and then");
            steps.End();
            gpu.Finish();
        }
    };
    run(render::CardSteps::kLists + kWindow - 1);
    Check(steps.Json() == "{}", "nothing is told before enough lists were read");
    run(1);
    const auto told = steps.Json();
    std::printf("  %s\n", told.c_str());
    Check(Of(told, "copies", 2) == kWindow && Of(told, "nothing", 2) == kWindow && Of(told, "all", 2) == kWindow && Of(told, "now and then", 2) == kWindow / 2,
          "each step was counted as often as it ran");
    Check(Of(told, "copies", 0) > 0 && Of(told, "copies", 0) <= Of(told, "copies", 1), "the low tenth is not over the median");
    Check(Of(told, "copies", 1) > Of(told, "nothing", 1) && Of(told, "all", 1) >= Of(told, "copies", 1), "the time belongs to the step that took it");

    // More steps than there is room for are left out, and the rest stays right.
    steps.Begin(gpu.list.Get());
    for (UINT i = 0; i < 2 * render::CardSteps::kMarks; ++i) steps.Mark("many");
    steps.End();
    gpu.Finish();

    steps.Forget();
    run(render::CardSteps::kLists + kWindow);
    Check(Of(steps.Json(), "copies", 2) == kWindow, "it starts again after it was let go");
}
