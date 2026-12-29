// Turns the table of signatures into places in the running game, all of them or none.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "decima/signatures.h"

namespace decima {

// Where each signature is, from the base of the mapped `image`, in the table's order. Empty, with every reason in
// `problem`, unless all of them match exactly once: a mod that knows only part of the game must not touch it.
std::vector<std::uint32_t> LocateAll(std::span<const std::uint8_t> image, std::span<const Signature> signatures,
                                     std::string& problem);

}  // namespace decima
