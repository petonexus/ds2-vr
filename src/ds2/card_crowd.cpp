#include "ds2/card_crowd.h"

#include <algorithm>
#include <utility>

namespace ds2 {
namespace {

std::atomic<const std::atomic<double>*> g_grant{nullptr}, g_others{nullptr};

double Told(const std::atomic<const std::atomic<double>*>& value) {
    const auto* told = value.load();
    return told ? told->load(std::memory_order_relaxed) : 0;
}

}  // namespace

bool CrowdRule::See(std::optional<float> others, bool pairs) {
    if (!others) return crowded_;
    const bool other = crowded_ ? !pairs || *others < kOver : pairs && *others >= kCrowded;
    in_row_ = other ? in_row_ + 1 : 0;
    if (in_row_ >= (crowded_ ? kEnds : kLasts)) crowded_ = !crowded_, in_row_ = 0;
    return crowded_;
}

CardPartsReader::CardPartsReader(std::array<CardWork, 3> work, std::function<double()> seconds) : work_(std::move(work)), seconds_(std::move(seconds)) {}

std::optional<CardParts> CardPartsReader::Read() {
    const double now = seconds_(), since = now - std::exchange(at_, now);
    std::array<float, 3> parts{};
    bool known = since > 0 && since < 3;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto ran = work_[i]();
        const auto had = std::exchange(had_[i], ran);
        known = known && ran && had && *ran >= *had;
        if (known) parts[i] = static_cast<float>(std::min(1., static_cast<double>(*ran - *had) * 1e-7 / since));
    }
    return known ? std::optional(CardParts{parts[0], parts[1], parts[2]}) : std::nullopt;
}

void HearCard(const live::Host* host) {
    g_grant = host ? host->value("card.grant", 0) : nullptr;
    g_others = host ? host->value("card.others", 0) : nullptr;
}

std::uint64_t GrantOf(std::uint64_t windows) {
    const double told = Told(g_grant);
    return told > 0 ? std::min(windows, static_cast<std::uint64_t>(told)) : windows;
}

float OthersOf(float read) {
    const double told = Told(g_others);
    return told > 0 ? static_cast<float>(told / 100) : read;
}

}  // namespace ds2
