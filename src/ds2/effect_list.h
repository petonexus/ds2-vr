// Which of the game's particle effects run, and one of them taken out at a time, to find the one that a slow place pays for. Bench only:
// until `effects start` or `effects survey` the game's jobs read one flag here.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "core/json.h"
#include "ds2/effect_survey.h"

namespace ds2 {

using EffectId = std::array<std::uint8_t, 16>;

inline std::string EffectName(const EffectId& id) {
    std::string out;
    for (const auto byte : id) {
        out += "0123456789abcdef"[byte >> 4];
        out += "0123456789abcdef"[byte & 15];
    }
    return out;
}

inline std::optional<EffectId> EffectOf(std::string_view name) {
    EffectId id{};
    if (name.size() != 2 * id.size()) return {};
    for (std::size_t i = 0; i < id.size(); ++i) {
        const auto read = std::from_chars(name.data() + 2 * i, name.data() + 2 * i + 2, id[i], 16);
        if (read.ec != std::errc{} || read.ptr != name.data() + 2 * i + 2) return {};
    }
    return id;
}

class EffectList {
public:
    static constexpr std::size_t kMost = 1000;  // of the 1,717 that the game loads, far more than run at once

    static constexpr std::uint64_t kFilter = 1;  // 0: off, higher numbers identify independent surveys
    std::uint64_t active() const noexcept { return active_.load(std::memory_order_relaxed); }
    bool Listening() const noexcept { return active() != 0; }
    void Count(std::uint64_t token, const void* instance, std::int32_t frame, std::int32_t cameras, bool running) {
        if (token > kFilter) survey_.Count(active_, token, instance, frame, cameras, running);
    }

    // One effect that the game runs in this frame, asked from any of its jobs. False when the bench wants it out.
    bool Runs(const EffectId& id, std::uint64_t now) {
        const std::lock_guard lock(lock_);
        if (active() != kFilter) return true;
        const bool out = out_.contains(id) || all_out_;
        if (const auto known = seen_.find(id); known != seen_.end() || seen_.size() < kMost) {
            auto& row = seen_[id];
            ++row.asked;
            row.last = now;
        }
        return !out;
    }

    // start, stop, `off NAME`, `off all`, `on` or nothing for the list, the ones asked most often first.
    std::string Command(std::string_view word, std::uint64_t now) {
        const std::lock_guard lock(lock_);
        if (active() > kFilter) {
            if (word != "stop") return R"({"ok": false, "why": "stop the current survey first"})";
            active_ = 0;
            return survey_.Finish(now - std::min(now, started_));
        }
        if (word == "survey") {
            if (Listening()) return R"({"ok": false, "why": "stop the effect list first"})";
            started_ = now;
            active_ = ++generation_;
            return R"({"ok": true, "survey": true})";
        }
        if (word == "start" || word == "stop") {
            seen_.clear(), out_.clear(), all_out_ = false;
            active_ = word == "start" ? kFilter : 0;
        } else if (word == "on") {
            out_.clear(), all_out_ = false;
        } else if (word == "off all") {
            all_out_ = true;
        } else if (word.starts_with("off ")) {
            const auto id = EffectOf(word.substr(4));
            if (!id) return R"({"ok": false, "why": "an effect is 32 hexadecimal digits"})";
            out_.insert(*id);
        } else if (!word.empty()) {
            return R"({"ok": false, "why": "effects survey, start, stop, off NAME, off all or on"})";
        }
        std::multimap<std::uint64_t, std::string, std::greater<>> rows;
        for (const auto& [id, row] : seen_)
            rows.emplace(row.asked, "[\"" + EffectName(id) + "\", " + std::to_string(row.asked) + ", " + std::to_string(now - std::min(now, row.last)) + "]");
        std::string list;
        for (const auto& [asked, text] : rows) list += (list.empty() ? "" : ", ") + text;
        return core::Json().Add("ok", true).Add("listening", Listening()).Add("out", all_out_ ? std::size_t{kMost} : out_.size())
            .Raw("effects", "[" + list + "]").Text();
    }

private:
    struct Row {
        std::uint64_t asked = 0, last = 0;
    };
    EffectSurvey survey_;
    std::uint64_t generation_ = kFilter, started_ = 0;
    std::atomic<std::uint64_t> active_{0};
    std::mutex lock_;
    std::map<EffectId, Row> seen_;
    std::set<EffectId> out_;
    bool all_out_ = false;
};

}  // namespace ds2
