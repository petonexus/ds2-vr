// The mod's own frames draw a larger share of the picture than the usual kind, and each of the two keeps the share that the player
// chose for it: one file, one row in the panel, two values.
#include "ds2/eyes.h"
#include "ds2/player_fit.h"
#include "panel_bench.h"

namespace {

using namespace panel_test;
using core::FitKey;

core::Fit InFile(Bench& bench) { return *core::Fit::FromJson(bench.Kept(bench.folder / "fit.json")); }

void EachKindOfFramesKeepsItsOwn() {
    Bench bench(false);
    Write(bench.folder / "fit.json", R"({"version": 4, "render_scale_percent": 60})");  // chosen for the usual kind
    ds2::UseOwnRenderScale(true);
    bench.Start();
    Check(ds2::EyeScale() == .8f && bench.Fit("render_scale_percent") == 80 && ds2::PlayerFit().Get(ds2::RenderScaleKey()) == 80,
          "the mod's own frames start at 80 %, whatever the other kind has");
    bench.OpenIt();
    bench.Click("setting.6.less");
    Check(ds2::EyeScale() == .75f && bench.Fit("render_scale_percent") == 75, "the same row moves it");
    Check(InFile(bench).Get(FitKey::OwnRenderScale) == 75 && InFile(bench).Get(FitKey::RenderScale) == 60, "and the other share stays in the file");

    ds2::UseOwnRenderScale(false);
    bench.Start();
    Check(ds2::EyeScale() == .6f && bench.Fit("render_scale_percent") == 60, "the usual kind is as it was");
    Check(bench.Ask("panel set render_scale_percent 70").Find("fit")->Find("render_scale_percent")->number == 70 && ds2::EyeScale() == .7f,
          "a command moves the share in use");
    Check(InFile(bench).Get(FitKey::OwnRenderScale) == 75 && InFile(bench).Get(FitKey::RenderScale) == 70, "and leaves that of the mod's own frames");

    ds2::UseOwnRenderScale(true);
    bench.Start();
    Check(ds2::EyeScale() == .75f, "which comes back with them");
    Check(bench.Ask("panel set render_scale_percent 60").Find("ok")->yes && ds2::EyeScale() == .6f && InFile(bench).Get(FitKey::OwnRenderScale) == 60 &&
              InFile(bench).Get(FitKey::RenderScale) == 70, "down to the share of the usual kind, when the card needs it");
    ds2::UseOwnRenderScale(false);
}

}  // namespace

int main() {
    EachKindOfFramesKeepsItsOwn();
    std::puts("own_scale: all passed");
}
