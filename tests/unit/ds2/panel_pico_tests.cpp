// A saved scale is still editable while small PICO buffers limit the active session.
#include "ds2/eyes.h"
#include "ds2/player_fit.h"
#include "panel_bench.h"

namespace {
using namespace panel_test;

void Limit(core::UiLanguage language, bool own, bool next) {
    const bool pt = language == core::UiLanguage::Portuguese;
    Bench bench(false);
    const auto file = bench.folder / "fit.json";
    core::Fit fit;
    fit.SetLanguage(language);
    fit.Player().guided = true;
    fit.Player().frames = (own == next) ? 1 : 0;
    fit.Set(core::FitKey::OwnRenderScale, 80);
    fit.Set(core::FitKey::RenderScale, 90);
    const auto original = fit.Json();
    Write(file, original);
    ds2::UseOwnRenderScale(own);
    bench.Start();
    bench.panel->Welcome(language);
    ds2::PictureNow sample{.offered = own, .pairs = 36, .drawn = 60, .measured_px = {1072, 1072, 1208}};
    const auto read = [&](const char* field) {
        bench.panel->SetPicture(sample, 13'888'889, 2);
        bench.Frames(50);
        return bench.Ask("panel").Find(field)->text;
    };
    bench.panel->SetPicture(sample, 13'888'889, 2);
    bench.OpenIt();
    const auto normal = read("form_told");
    Check(normal.find("PICO") == std::string::npos, "ordinary 60% input is not evidence of a PICO limit");
    sample.pico_limit = 60;
    const auto limited = read("form_told");
    Check(limited.find("PICO") != std::string::npos && limited.find("60%") != std::string::npos &&
          limited.find(fit.Player().frames ? "90 %" : "80 %") != std::string::npos, "keep the selected scale next to the temporary limit: " + limited);
    Check(limited.find(next ? (pt ? "reabrir" : "next launch") : (pt ? "salv" : "saved")) != std::string::npos,
          "explain whether this setting is for the active mode: " + limited);
    bench.Click("group.4");
    const auto stats = read("performance_told");
    for (const auto* word : {"PICO", "60 %", "1072", "1208", pt ? "2 vistas" : "2 views"})
        Check(stats.find(word) != std::string::npos, "retain the actual scale, submitted views and measured input: " + stats);
    sample.drawn = 55;
    sample.measured_px = {};
    const auto smaller = read("performance_told");
    Check(smaller.find("55 %") != std::string::npos && smaller.find("1072") == std::string::npos, "a ceiling is not a measurement");
    sample.pico_limit = 0;
    Check(read("performance_told").find("PICO") == std::string::npos, "remove the label as soon as the limit goes away");
    bench.Click("group.0");
    sample.drawn = 60;
    sample.measured_px = {1072, 1072, 1208};
    Check(read("form_told") == normal && bench.Kept(file) == original, "temporary recovery never rewrites the profile");
    ds2::UseOwnRenderScale(false);
}

}  // namespace

int main() {
    unsigned cap = 0;
    ds2::SetEyeScale(.8f);
    ds2::LimitForPico(true);
    Check(ds2::EyeScale(&cap) == .6f && cap == 60, "read the ceiling together with the capped scale");
    ds2::SetEyeScale(.55f);
    Check(ds2::EyeScale(&cap) == .55f && cap == 60, "a saved lower scale remains effective");
    ds2::SetEyeScale(.8f);
    ds2::LimitForPico(false);
    Check(ds2::EyeScale(&cap) == .8f && cap == 0, "restore the saved scale and clear the limit on release");
    for (const auto language : {core::UiLanguage::English, core::UiLanguage::Portuguese})
        for (bool own : {false, true}) for (bool next : {false, true}) Limit(language, own, next);
}
