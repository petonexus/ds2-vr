// Each logical control reads one physical input. These source numbers are part of fit.json.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace core {

struct JsonValue;

struct ControlMap {
    int profile = 0;  // 0 Touch, 1 Index
    // Menu, L3, R3, A, B, X, Y, left/right trigger, left/right grip, left/right stick.
    // On Index, Menu is the left trackpad press, 13 the right, X/Y the left A/B.
    std::array<int, 13> sources{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

    constexpr bool Valid() const {
        if (profile != 0 && profile != 1) return false;
        std::array<bool, 14> used{};
        const auto group = [](int slot) { return slot < 7 || slot == 13 ? 0 : slot < 11 ? 1 : 2; };
        for (std::size_t i = 0; i < sources.size(); ++i) {
            const int value = sources[i];
            if (value < 0 || value >= 13 + profile || used[value] || group(value) != group(static_cast<int>(i))) return false;
            used[value] = true;
        }
        return true;
    }

    // The three choices supported by Alpha 2.5. Store these exactly as before.
    constexpr bool Simple() const {
        if (profile || sources[0] < 0 || sources[0] > 2) return false;
        ControlMap legacy;
        legacy.sources[sources[0]] = 0;
        legacy.sources[0] = sources[0];
        return sources == legacy.sources;
    }

    // A single atomic snapshot for readers on the render and input threads.
    constexpr std::uint64_t Packed() const {
        auto word = static_cast<std::uint64_t>(profile);
        for (int value : sources) word = (word << 4) | static_cast<std::uint64_t>(value);
        return word;
    }

    static constexpr ControlMap Unpack(std::uint64_t word) {
        ControlMap map;
        for (std::size_t i = map.sources.size(); i > 0; --i) {
            map.sources[i - 1] = static_cast<int>(word & 15);
            word >>= 4;
        }
        map.profile = static_cast<int>(word);
        return map;
    }

    std::string Json() const;
    bool Read(const JsonValue& values);
    bool operator==(const ControlMap&) const = default;
};

}  // namespace core
