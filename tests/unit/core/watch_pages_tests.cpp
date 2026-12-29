// A visit to the native upper-left region must survive wrist motion and remain reachable from the grid.
#include "core/wrist.h"
#include "core/wrist_orders.h"

#include <cstdio>
#include <cstdlib>

namespace {

using core::WristReader;

void Check(bool value, const char* label) {
    if (value) return;
    std::fprintf(stderr, "watch pages: %s\n", label);
    std::exit(1);
}
}  // namespace

int main() {
    using core::OrderPages;
    const std::array<core::WristOrder, 7> orders{{{"A", "first"}, {"B", "second"}, {"C", "third"}, {"D", "fourth"},
                                                 {"E", ""}, {"F", "sixth"}, {"G", "last"}}};
    OrderPages pages;
    for (const std::size_t count : {0u, 1u, 3u, 4u, 6u, 7u}) {
        auto rows = std::span(orders).first(count);
        pages.Follow(count, 0);
        Check(pages.Rows(rows).size() == std::min(count, OrderPages::kPageSize), "first three rows");
        Check(!pages.Previous() && pages.Next(count) == (count > 3), "available directions on the first page");
    }
    pages.Follow(7, 1);
    Check(pages.Rows(orders).size() == 3 && pages.Rows(orders).front().action == "D", "second page");
    WristReader reader;
    const core::Vec3 rest{0, 0, -.5f}, pulled{0, 0, -.425f};
    Check(!reader.Follow(true, rest, {}, 100) && !reader.Follow(true, pulled, {}, 110) && !reader.tile(), "a pull opens no loupe");
    Check(pages.first() == 3, "and the order page stays");
    pages.Follow(7, 1);
    Check(!pages.Next(7) && pages.Rows(orders).size() == 1, "single order on the last page");
    pages.Follow(7, 1);
    Check(pages.first() == 6, "the last page cannot wrap");
    pages.Follow(6, 0);
    Check(pages.first() == 3 && pages.Rows(std::span(orders).first(6)).size() == 3, "completion clamps an invalid page");
    pages.Follow(6, -1);
    Check(!pages.Previous() && pages.Rows(orders).front().action == "A", "go back one page");
}
