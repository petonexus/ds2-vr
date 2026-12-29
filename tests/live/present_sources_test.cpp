// A status command can run while a Present arrives. Check both places that formerly discarded that Present.
#include "loader/present_sources.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {

using namespace ds2vr::presentation_probe;

void Check(bool ok, const char* reason) {
    if (ok) return;
    std::fprintf(stderr, "present sources: %s\n", reason);
    std::exit(1);
}

void ReportsOverlapPresents() {
    Sources sources;
    auto owner = std::make_shared<Seen>();
    auto& row = *owner;
    // Only the address is compared. No fake COM calls or real windows.
    row.address = reinterpret_cast<IDXGISwapChain*>(&row);
    row.color_origin = ColorOrigin::Set;
    row.color_space = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    sources.all[0] = owner;
    Check(sources.Find(row.address) == owner && sources.ForDelivery(row) == row.color_space, "valid native swapchain");

    {
        const std::lock_guard hold(sources.reports);
        std::thread present([&] {
            for (int i = 0; i < 5400; ++i) {
                Check(sources.Find(row.address) == owner, "a status or queue update dropped the chain lookup");
                Check(sources.ForDelivery(row) == row.color_space, "a status or queue update dropped the handoff");
            }
        });
        present.join();
    }
    {
        const auto editing = sources.Edit();
        std::thread present([&] {
            Check(!sources.Find(row.address) && !sources.ForDelivery(row), "never wait for a real source change");
        });
        present.join();
    }
    Check(sources.lookup_busy == 1 && sources.handoff_busy == 1,
          "count the two actual conflicts without counting any of the 5400 normal deliveries");
    row.resizes_in_flight = 1;
    Check(!sources.ForDelivery(row), "no picture during a resize");
    row.resizes_in_flight = 0;
    row.proxied = true;
    Check(!sources.ForDelivery(row), "no proxy");
    row.proxied = false;
    row.queue_confirmed = false;
    Check(!sources.ForDelivery(row), "unverified queue");
    row.queue_confirmed = true;
    row.color_origin = ColorOrigin::Unknown;
    Check(!sources.ForDelivery(row), "unknown color space after a resize");
    row.color_origin = ColorOrigin::Set;
    sources.all[0] = std::make_shared<Seen>();
    sources.all[0]->address = row.address;
    Check(!sources.ForDelivery(row), "a replacement chain retires a previously acquired row");
}

}  // namespace

int main() {
    ReportsOverlapPresents();
    return 0;
}
