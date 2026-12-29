#include "ds2/eye_proof_identity.h"

int main() {
    constexpr ds2::EyeProofIdentity first{12, 4, 66, 8, 2, 900, 1000, 2000};
    const ds2::EyeProofIdentity next{13, 5, 68, 8, 2, 922, 1022, 2022};
    if (!first.Valid() || !next.Follows(first) || first.Follows(next)) return 1;
    for (auto index = 0; index < 4; ++index) {
        auto bad = next;
        if (index == 0) ++bad.publication;
        if (index == 1) ++bad.epoch;
        if (index == 2) ++bad.lease;
        if (index == 3) bad.source_display = bad.display + 1;
        if (bad.Follows(first)) return 2 + index;
    }
}
