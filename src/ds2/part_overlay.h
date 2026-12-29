// A part of the game's interface as an overlay of the headset: where it stands, what of its picture it shows, and the image
// that it needs.
#pragma once

#include "core/pose.h"
#include "core/subtitles.h"
#include "render/region_ring.h"
#include "xr/session.h"

namespace ds2 {

// `width` is in metres. False without a picture, which leaves the overlay as it was. An empty `box` is the whole picture.
inline bool LayPart(xr::Overlay& overlay, const render::RegionNewest& newest, float light, const core::Pose& pose, float width,
                    const core::PixelRect& box) {
    const auto& picture = newest.picture;
    if (!picture || !picture->width || !picture->height) return false;
    const core::PixelRect crop = box.width && box.height ? box : core::PixelRect{0, 0, picture->width, picture->height};
    // One swapchain for every crop. Only the drawn top-left rectangle is submitted to the runtime.
    overlay.image_width = picture->texture_width;
    overlay.image_height = picture->texture_height;
    overlay.width = crop.width;
    overlay.height = crop.height;
    const auto& [q, p] = pose;
    overlay.plane = {{{q.x, q.y, q.z, q.w}, {p.x, p.y, p.z}}, width, width * crop.height / crop.width};
    overlay.pixels = {newest.crop_content ? newest.crop_content : picture->id, crop, light};
    return true;
}

}  // namespace ds2
