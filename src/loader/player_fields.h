// The player reads the game's DXGI adapter and the size reported by its renderer.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/json.h"
#include "core/json_read.h"

namespace ds2vr {

// This suffix belongs to a single complete measurement. It is never inferred from a small viewport.
inline constexpr std::string_view kPicoResolution = " PICO 60";

inline bool FitsPicoLimit(unsigned w, unsigned h, unsigned x, unsigned y) {
    // The game draws the two eyes in blocks of 16 pixels and rounds the proportional height up to eight.
    return w && h && x && y && x % 8 == 0 && y % 8 == 0 && x >= w * .5 && x <= w * .6 + 8 &&
           std::ceil(static_cast<double>(h) * x / (8.0 * w)) * 8 == y;
}

// The dimensions here are the two eyes together, as in the developer's card check.
// Missing measurements must stay missing. An old or malformed viewport never proves a render scale.
inline std::string MeasuredStatus(std::string status, std::string_view pair, bool clear) {
    if (status.size() < 3 || status.front() != '{' || status.back() != '}') return {};
    std::string error;
    const auto root = core::ReadJson(pair, error);
    const auto* pulse = root ? root->Find("pulse") : nullptr;
    const auto* viewport = pulse ? pulse->Find("viewport") : nullptr;
    core::Json fields;
    fields.Add("measure_menu_clear", clear);
    if (viewport && viewport->IsArray() && viewport->items.size() == 4) {
        const auto& edges = viewport->items;
        bool valid = true;
        for (const auto& edge : edges)
            valid &= edge.IsNumber() && edge.number >= 0 && edge.number <= 32768 && edge.number == std::trunc(edge.number);
        if (valid && edges[2].number > edges[0].number && edges[3].number > edges[1].number) {
            const auto width = static_cast<unsigned>(edges[2].number - edges[0].number);
            const auto height = static_cast<unsigned>(edges[3].number - edges[1].number);
            fields.Add("measure_drawn_width", width);
            fields.Add("measure_drawn_height", height);
            const auto vr = core::ReadJson(status, error);
            const auto dimension = [&](const char* key) {
                const auto* v = vr ? vr->Find(key) : nullptr;
                if (!v || !v->IsNumber() || v->number < 1 || v->number > 20'000 || std::trunc(v->number) != v->number) return 0u;
                return static_cast<unsigned>(v->number);
            };
            const auto w = dimension("eye_width"), h = dimension("eye_height");
            const auto* state = vr ? vr->Find("state") : nullptr;
            if (w && h && !(width % 2) && state && state->IsString() && state->text == "eyes") {
                auto line = "eye resolution " + std::to_string(w) + " " + std::to_string(h) + " " +
                            std::to_string(width / 2) + " " + std::to_string(height);
                // Status and the measured rectangle arrive separately. Suppress a stale or ambiguous label.
                const auto* scale = vr->Find("eye_percent");
                if (dimension("pico_limit_percent") == 60 && scale && scale->IsNumber() &&
                    scale->number >= 50 && scale->number <= 60.0001 && std::abs(width / 2 - w * scale->number / 100) < 8 &&
                    FitsPicoLimit(w, h, width / 2, height)) line += kPicoResolution;
                fields.Add("measure_eye_resolution", line);
                const auto* input = pulse->Find("input");
                if (input && input->IsString() && (input->text == "native" || input->text == "reduced"))
                    fields.Add("measure_input", "VR: stereo input " + input->text);
            }
        }
    }
    status.pop_back();
    status += ", " + fields.Text().substr(1);
    return status;
}

inline std::string RecordedCard(std::string_view status) {
    std::string error;
    const auto root = core::ReadJson(status, error);
    const auto* memory = root ? root->Find("game_memory") : nullptr;
    const auto* samples = memory ? memory->Find("samples") : nullptr;
    if (!samples || !samples->IsNumber() || !(samples->number > 0)) return "null";
    core::Json result;
    result.Add("scope", "process");
    for (auto key : {"used_mb", "budget_mb", "outside_mb", "outside_budget_mb", "demoted_mb", "age_ms"}) {
        const auto* value = memory->Find(key);
        if (value && value->IsNumber() && value->number >= 0 && value->number <= 1e9)
            result.Add(key, static_cast<std::uint64_t>(value->number));
    }
    const auto* busy = root->Find("card_busy_percent");
    if (busy && busy->IsNumber() && busy->number > 0 && busy->number <= 100) result.Add("busy_percent", busy->number);
    return result.Text();
}

inline std::string RecordedRates(std::string_view status, unsigned long pid) {
    std::string error;
    const auto root = core::ReadJson(status, error);
    const auto* session = root ? root->Find("session") : nullptr;
    const auto* owner = session ? session->Find("pid") : nullptr;
    const auto* exe = session ? session->Find("process") : nullptr;
    if (!pid || !owner || !owner->IsNumber() || owner->number != pid || !exe || !exe->IsString() || exe->text != "DS2.exe") return "null";
    if (const auto* schema = root->Find("schema"); schema && (!schema->IsNumber() || schema->number != 1)) return "null";
    core::Json result;
    for (auto key : {"multiplier", "app_fps", "output_fps", "display_hz", "latency_ms"}) {
        const auto* value = root->Find(key);
        if (value && value->IsNumber() && value->number >= 0 && value->number <= 1e6) result.Add(key, value->number);
        else result.Raw(key, "null");
    }
    for (auto key : {"generating", "paused"}) {
        const auto* value = root->Find(key);
        if (value && value->IsBool()) result.Add(key, value->yes);
        else result.Raw(key, "null");
    }
    return result.Text();
}

}  // namespace ds2vr
