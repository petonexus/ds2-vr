#include "ds2/wrist_trace.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

void Has(std::string_view json, std::string_view field) {
    if (json.find(field) != json.npos) return;
    std::fprintf(stderr, "wrist trace: missing %.*s\n", static_cast<int>(field.size()), field.data());
    std::exit(1);
}

int main() {
    using enum ds2::WristBlock;
    ds2::WristTrace trace;
    trace.Observe(80, Pose, {}, false, false);
    trace.Observe(90, Tracking, {}, false, false);
    trace.Observe(100, Resource, {}, false, false);
    trace.Observe(112, Count, 0, false, true);
    trace.Observe(210, Count, 1, true, false);
    trace.ReadCost(62);
    trace.ReadCost(81);
    trace.Loupe(13);
    trace.Loupe(13);
    trace.Loupe(18);
    trace.Loupe(0);
    trace.Page();
    const auto active = trace.Json();
    for (const auto field : {"\"first_eligible_ms\": 100", "\"first_valid_ms\": 210", "\"first_submitted_ms\": 112",
                             "\"age_ms\": 1", "\"eligible\": 3", "\"submitted\": 1", "\"no_data\": 2",
                             "\"gestures\": 1", "\"last_gesture_ms\": 100", "\"last_gesture_valid_after_ms\": 110",
                             "\"last_gesture_submitted_after_ms\": 12",
                             "\"no_submit\": 2", "\"reads\": 2", "\"read_us\": 143",
                             "\"resource\": 1", "\"pose\": 1", "\"tracking\": 1", "\"page_changes\": 1",
                             "\"loupe_open\": 1", "\"loupe_close\": 1", "\"loupe_move\": 1"})
        Has(active, field);
    trace.Observe(220, Action, {}, false, false);
    Has(trace.Json(), "\"age_ms\": null");
    trace.Observe(240, Count, 0, true, true);
    const auto again = trace.Json();
    Has(again, "\"first_eligible_ms\": 100");
    Has(again, "\"gestures\": 2");
    Has(again, "\"last_gesture_ms\": 240");
    Has(again, "\"last_gesture_valid_after_ms\": 0");
    Has(again, "\"last_gesture_submitted_after_ms\": 0");
    Has(again, "\"last_monitor\": null");
    Has(again, "\"last_details\": null");
    trace.Submitted(ds2::WristMonitorSample{core::UiLanguage::Portuguese, 242, 239});
    trace.Submitted(ds2::WristDetailsSample{core::UiLanguage::Portuguese, 243, 233, 238, 2, 0, true,
                                           {{3, std::nullopt, 1}, 40.5f, 114.f}});
    const auto submitted = trace.Json();
    Has(submitted, "\"last_monitor\": {\"language\": \"pt-BR\", \"submitted_tick_ms\": 242, \"read_tick_ms\": 239}");
    Has(submitted, "\"orders_read_tick_ms\": 233");
    Has(submitted, "\"cargo_read_tick_ms\": 238");
    Has(submitted, "\"actions\": 2");
    Has(submitted, "\"left\": null");
    Has(submitted, "\"weight_kg\": 40.500000");
    Has(submitted, "\"capacity_kg\": 114.000000");
    Has(submitted, "\"warning_at_kg\": null");
    Has(submitted, "\"weight_state\": null");
    trace.Submitted(ds2::WristDetailsSample{core::UiLanguage::Portuguese, 245, 233, 244, 2, 0, true,
                                           {{3, std::nullopt, 1}, 40.5f, 114.f, 40.5f}});
    const auto caution = trace.Json();
    Has(caution, "\"warning_at_kg\": 40.500000");
    Has(caution, "\"weight_state\": 1");
    trace.Reset();
    trace.Loupe(13);
    const auto after = trace.Json();
    Has(after, "\"last_monitor\": null");
    Has(after, "\"last_details\": null");
    for (const auto field : {"\"first_eligible_ms\": null", "\"first_valid_ms\": null", "\"first_submitted_ms\": null",
                             "\"age_ms\": null", "\"submitted\": 0", "\"page_changes\": 0", "\"loupe_open\": 1",
                             "\"loupe_close\": 0", "\"resource\": 0", "\"action\": 0"})
        Has(after, field);
}
