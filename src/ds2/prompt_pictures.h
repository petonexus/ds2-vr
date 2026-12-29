// Our own pictures (core::DrawControl) as pictures of the game's interface, each made when it is first asked for.
#pragma once

#include <string>

#include "core/control_art.h"
#include "core/live.h"

namespace ds2 {

// False when the game's functions for it are not all known: then PromptPicture gives nothing.
bool StartPromptPictures(const live::Host& host);
// What the game takes for the icon of a button, or null. One that could not be made is never tried again, nor any after it.
const void* PromptPicture(core::ControlArt art, bool hold);
std::string PromptPicturesJson();

}  // namespace ds2
