#include "ds2/scanner_probe.h"

#include <cstdio>

#include "core/json.h"

namespace ds2 {

std::string ScannerJson(const std::optional<decima::ScannerState>& state) {
    if (!state) return core::Json().Add("ok", false).Add("why", "no sensor manager of the game's to read").Text();
    return core::Json().Add("ok", true).Add("scans", state->scans).Add("running", state->running).Text();
}

bool ScannerCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "scanner") return false;
    std::snprintf(answer, size, "%s", ScannerJson(decima::ReadScanner()).c_str());
    return true;
}

}  // namespace ds2
