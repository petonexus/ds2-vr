// The game's post effects in the headset. Motion blur smears every turn of the head, depth of field blurs what the eyes focus
// on by themselves, and lens flares put ghosts at a depth the eyes cannot fuse. Vignette, grain, radial blur, lens distortion
// and chromatic aberration are drawn around a centre of the screen, and in a pair that is not where each eye looks: the right
// eye's rectangle is the whole picture, and a final pass that some of them may go to sees both eyes as one. The headset's
// lenses darken, bend and split colour already. So a pair is drawn without them all, and the game has them again, as its
// options say, for the flat picture and the screen of menus. The game's camera shake moves and turns the camera and changes
// its lens while the head is still, so the shake goes too while a pair is drawn; the bloom stays, weaker and
// without its lens dirt.
#pragma once

#include <cstddef>
#include <string_view>

#include "core/live.h"

namespace ds2 {

void StartEyePost(const live::Host& host);
// Once a frame: what the picture shows now decides the post effects of the frames to come.
void HoldEyePost();
// The game's own options decide again.
void StopEyePost();

// `post`: the mask of post effects, whether a pair holds it, and the options for the vignette, motion blur and lens flares.
bool EyePostCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
