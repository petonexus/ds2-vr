#include "decima/locate.h"

#include "decima/scan.h"

namespace decima {

std::vector<std::uint32_t> LocateAll(std::span<const std::uint8_t> image, std::span<const Signature> signatures,
                                     std::string& problem) {
    problem.clear();
    const std::optional<Section> text = TextSection(image);
    if (!text) {
        problem = "the game's code cannot be read";
        return {};
    }
    std::vector<std::uint32_t> places;
    for (const Signature& signature : signatures) {
        const std::optional<Pattern> pattern = ParsePattern(signature.pattern);
        const Single match = pattern ? FindExactlyOne(text->bytes, *pattern) : Single{};
        if (match.found != Found::kOne) {
            problem += (problem.empty() ? "" : "; ") + std::string(signature.name) +
                       (match.found == Found::kNone ? " is not there" : " is there more than once");
            continue;
        }
        places.push_back(text->rva + static_cast<std::uint32_t>(match.offset));
    }
    if (!problem.empty()) places.clear();
    return places;
}

}  // namespace decima
