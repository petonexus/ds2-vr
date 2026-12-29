// What the hands felt of the balance, for `vr status`: a trial reads it, and a headset session shows how often they shook.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"

namespace ds2 {

class BalanceNote {
public:
    // Once a frame, on the session's thread.
    void Look(std::optional<std::size_t> side, float strength, bool arms_open) {
        const int now = side ? (*side ? 1 : -1) : 0;
        if (now && now != side_.load()) ++pulls_;
        if (arms_open && !open_.load()) ++opened_;
        side_ = now, strength_ = side ? strength : 0, open_ = arms_open;
        if (side && strength > most_.load()) most_ = strength;
    }
    std::string Json() const {
        const int side = side_;
        return core::Json().Add("side", side ? (side > 0 ? "right" : "left") : "none").Add("strength", strength_.load())
            .Add("pulls", pulls_.load()).Add("most", most_.load()).Add("arms_open", open_.load()).Add("arms_opened", opened_.load()).Text();
    }

private:
    std::atomic<int> side_ = 0;
    std::atomic<float> strength_ = 0, most_ = 0;
    std::atomic<bool> open_ = false;
    std::atomic<std::uint64_t> pulls_ = 0, opened_ = 0;
};

}  // namespace ds2
