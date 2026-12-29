// The game's like by a thumb up (issue 157): the game looks for a structure to like in first person again, and a wish of the
// hands answers its own prompt. No button is pressed, so without an offer nothing happens, and never a shout. On from
// the start. Headset testing confirmed the prompt. The simulated trials have yet to confirm a successful response.
// `set like.thumb 0` turns it off.
#pragma once

#include <cstddef>

namespace live { struct Host; }

namespace ds2 {

void StartLikes(const live::Host& host);
// How many likes of the hands the game took since the mod started. On any thread.
unsigned LikesGiven();
// "like ask" from the hands, for a thumb up: taken only while the game has a like on offer. "like look" and "like status" say what is on offer, how
// often the game has looked, what came of the wishes, and how far the nearest thing is that could be liked. On any thread.
bool LikeCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
