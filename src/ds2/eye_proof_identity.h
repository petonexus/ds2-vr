#pragma once

#include <cstdint>

namespace ds2 {

struct EyeProofIdentity {
    std::uint64_t id = 0, publication = 0, serial = 0, lease = 0, epoch = 0;
    std::int64_t source_display = 0, display = 0, present = 0;

    bool Valid() const {
        return id && publication && serial && lease && present > 0 && source_display > 0 && display >= source_display;
    }
    bool Follows(const EyeProofIdentity& old) const {
        return Valid() && id > old.id && publication > old.publication && publication - old.publication == 1 &&
               serial > old.serial && lease == old.lease && epoch == old.epoch && present > old.present &&
               display > old.display && source_display > old.source_display;
    }
};

}  // namespace ds2
