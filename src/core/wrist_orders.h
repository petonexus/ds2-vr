#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace core {

struct WristOrder {
    std::string action, destination;
    std::uint8_t type = 0;  // the game's kind of mission
    bool current = false;   // the one whose next step the game's own menu shows
    bool operator==(const WristOrder&) const = default;
};

enum class CargoWarning : std::uint8_t { Caution, Critical };

struct WristCargo {
    std::array<std::optional<std::uint16_t>, 3> pieces;
    std::optional<float> weight, capacity;
    // An explicit warning from the same observation. Kilograms alone do not determine the native HUD state.
    std::optional<CargoWarning> warning{};
    bool operator==(const WristCargo&) const = default;
};

class OrderPages {
public:
    static constexpr std::size_t kPageSize = 3;
    void Follow(std::size_t count, int step) {
        const auto last = count ? (count - 1) / kPageSize : 0;
        page_ = std::min(page_, last);
        if (step < 0 && page_) --page_;
        if (step > 0 && page_ < last) ++page_;
    }
    std::size_t first() const { return page_ * kPageSize; }
    bool Previous() const { return page_ != 0; }
    bool Next(std::size_t count) const { return count && page_ < (count - 1) / kPageSize; }
    std::span<const WristOrder> Rows(std::span<const WristOrder> orders) const {
        const auto offset = std::min(first(), orders.size());
        return orders.subspan(offset, std::min(kPageSize, orders.size() - offset));
    }

private:
    std::size_t page_ = 0;
};

}  // namespace core
