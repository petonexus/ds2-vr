// A look at the Odradek's scan counter while the game runs, to learn which button of the pad starts a scan.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "decima/scanner.h"

namespace ds2 {

// The answer of `scanner` for what ReadScanner gave: one line of JSON.
std::string ScannerJson(const std::optional<decima::ScannerState>& state);
// `scanner`: the scans the game has started and whether one is running. False for any other request.
bool ScannerCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
