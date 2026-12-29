// Which part of an eye a larger DLSS makes can change from one pair to the next (ds2/one_eye_part.h). Its last picture then shows another part, and
// it can go on from that one only if the motion says where each pixel was in it.
#pragma once

#include <d3d12.h>

#include <string>

#include "render/middle_pictures.h"
#include "render/part_move.h"

namespace render {

// Records it for the part `place` of `whole`, into the corner of `part`, which belongs to `picture` and was made by PartInput. Both rest in
// kEyeInputState. The host binds its own compute state after the upscaler. False with the reason in `why`, and then nothing was recorded.
bool TakeMoved(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, ID3D12Resource* whole, const MiddlePlace& place, const PartMove& move, ID3D12Resource* part, std::string& why);

}  // namespace render
