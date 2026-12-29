// Which parts of which guns the mod has hidden, so that they come back. A gun is hidden while it is in the hand and may be in
// its holster when the headset goes off, so every gun is remembered and not only the last.
#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "decima/gun_aim.h"

namespace ds2 {

class HiddenOptics {
public:
    void Add(const decima::Gun& gun, std::uint64_t parts) {
        if (!parts) return;
        const auto known = std::ranges::find_if(guns_, [&](const auto& one) {
            return one.first.weapon == gun.weapon && one.first.id == gun.id;
        });
        if (known != guns_.end()) {
            known->second |= parts;
            return;
        }
        if (guns_.size() == kMost) guns_.erase(guns_.begin());  // guns that were left behind long ago
        guns_.emplace_back(gun, parts);
    }
    // Everything hidden so far. What cannot be shown yet is added again.
    std::vector<std::pair<decima::Gun, std::uint64_t>> Take() { return std::exchange(guns_, {}); }
    std::size_t size() const { return guns_.size(); }

private:
    static constexpr std::size_t kMost = 32;
    std::vector<std::pair<decima::Gun, std::uint64_t>> guns_;
};

}  // namespace ds2
