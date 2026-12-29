#include "loader/start.h"

#include "decima/locate.h"
#include "loader/host.h"
#include "loader/run.h"

namespace ds2vr {

bool Start(Log& log) {
    auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    const Range image = RangeOf(GetModuleHandleW(nullptr));
    std::string problem;
    const auto found = decima::LocateAll({base, image.size}, decima::kSignatures, problem);
    if (!problem.empty()) {
        log.Line("VR stays off: " + problem + ". Changing nothing; the game runs as it is.");
        return false;
    }
    log.Line("found all " + std::to_string(found.size()) + " places in the game");
    std::vector<Place> places;
    for (std::size_t i = 0; i < found.size(); ++i) {
        places.push_back({std::string(decima::kSignatures[i].name), base + found[i]});
    }
    // From here on the game runs through this DLL, so it can never be unloaded.
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<LPCWSTR>(&Start), &self);
    RunMod(*new Host(log, log.folder(), std::move(places), {}));
    return true;
}

}  // namespace ds2vr
