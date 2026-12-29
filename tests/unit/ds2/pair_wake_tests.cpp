#include "ds2/pair_wake.h"

#include <cstdio>
#include <thread>

int main() {
    ds2::PairWake wake;
    if (wake.Wait(0) != WAIT_TIMEOUT) return 1;
    wake.Signal();
    wake.Signal();
    if (wake.Wait(0) != WAIT_OBJECT_0 || wake.Wait(0) != WAIT_TIMEOUT) {
        std::fprintf(stderr, "a pair arriving before the wait must wake it exactly once\n");
        return 1;
    }
    std::jthread producer([&] { wake.Signal(); });
    return wake.Wait(1000) == WAIT_OBJECT_0 ? 0 : 1;
}
