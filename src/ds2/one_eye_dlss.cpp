#include "ds2/one_eye_dlss.h"

#include "ds2/pair_guides.h"
#include "render/eye_output.h"
#include "render/eye_stops.h"
#include "render/middle_pictures.h"
#include "render/part_motion.h"

namespace ds2 {

using namespace decima::dlss;

bool EnlargeTurn(const TurnFed& fed, const TurnLarger& wanted, const std::array<bool, 2>& drew, std::uint64_t draw,
                 const std::function<bool(const Arguments&, const Tile&, std::uint32_t)>& send, std::string& why) {
    const auto of = [](Size size) { return std::array{static_cast<UINT>(size.width), static_cast<UINT>(size.height)}; };
    const auto [wide, high] = of(wanted.size.made);
    const bool single = drew[0] != drew[1];
    // One texture for both, one after the other, as in the form with whole eyes.
    const auto told = "made: what each eye is shown, " + std::to_string(wide) + " x " + std::to_string(high);
    for (std::size_t side = 0; side < 2; ++side) {
        if (!drew[side]) continue;
        const auto& in = fed.tiles[single ? 0 : side];
        const auto& own = wanted.parts[side];
        const auto part = Tile{in.drawn_left + own.drawn_left, 0, own.drawn, own.shown, in.drawn_top + own.drawn_top};
        auto* const output = render::LargerEye(fed.picture, 0, wide, high, why);
        if (!output) return false;
        render::MiddlePlace place{static_cast<UINT>(own.drawn_left), static_cast<UINT>(own.drawn_top), of(own.drawn)[0], of(own.drawn)[1]};
        auto motion = fed.motion[single ? 0 : side];
        Picture hint{};
        // DLSS reads the motion from the corner of its picture, whatever part it is told of. All of the left tile begins there by itself, and
        // an eye drawn alone may have no room elsewhere. For any other: room for an eye drawn in full, once for both.
        if (part.drawn_left || part.drawn_top || wanted.moves[side]) {
            const auto input = render::PartInput(fed.picture, fed.vectors, fed.mask, of(in.shown)[0], of(in.shown)[1], why);
            if (!input) return false;
            auto* const from = static_cast<ID3D12Resource*>(motion.resource);
            if (const auto& move = wanted.moves[side]; !move) render::TakeMiddle(fed.list, from, render::kEyeInputState, place, input->motion);
            else if (!render::TakeMoved(fed.list, fed.picture, from, place, *move, input->motion, why)) return false;
            motion = {input->motion, render::kEyeInputState};
            place.left = static_cast<UINT>(part.drawn_left), place.top = static_cast<UINT>(part.drawn_top);
            if (input->hint) render::TakeMiddle(fed.list, fed.mask, fed.mask_state, place, input->hint), hint = {input->hint, render::kEyeInputState};
        }
        const auto eye = side ? Eye::Right : Eye::Left;
        if (!send(Alone(fed.whole, part, {output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS}, motion, hint), part, MiddleViewport(eye, wanted.size.number))) {
            why = "DLSS refused it";  // for want of memory, as a rule
            return false;
        }
        std::array<render::MiddleOutput, 2> outputs{};
        outputs[side] = {output, place, {static_cast<UINT>(in.drawn_left), static_cast<UINT>(in.drawn_top), of(in.drawn)[0], of(in.drawn)[1]},
                         static_cast<UINT>(in.shown_left), of(in.shown)[0], of(in.shown)[1], true};
        if (wanted.all && !render::PutSmaller(fed.list, fed.picture, fed.picture_state, outputs[side], why)) return false;
        // Before the trails of snow are cleaned away: both have the same ones, so the difference has none. A pair that is not kept is no refusal.
        GamePairGuides().KeepStops(fed.list, fed.vectors, fed.picture, fed.picture_state, outputs, draw, told, why, !single && side);
    }
    return true;
}

}  // namespace ds2
