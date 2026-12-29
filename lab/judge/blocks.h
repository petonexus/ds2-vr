// Block matching between the two eyes: where does each textured patch of the left picture appear in the right one?
#pragma once

#include <vector>

#include "picture.h"

namespace judge {

struct Match {
    double x, y;    // centre of the patch in the left picture, in pixels
    double dx, dy;  // left position minus right position: positive dx is a nearer thing, positive dy a lower left
    double score;   // correlation of the finest comparison, 1 is the same patch
};

struct Matches {
    std::vector<Match> good;  // patches seen in both pictures, once, and from either side
    int blocks = 0;           // patches tried
    int textured = 0;         // patches of the left picture with enough detail to be found again
    int textured_right = 0;   // the same count for the right picture, on the same grid
    int ambiguous = 0;        // textured patches whose twin is one of several alike, or at the end of the search: patterns that repeat
    int beyond = 0;           // textured patches found again only nearer than the reach of the search: a view blocked up close
};

// The two pictures must have the same size. Everything is searched on a small copy, and each answer is then
// refined on the pictures themselves, so a match is exact to a fraction of a pixel.
Matches MatchBlocks(const Gray& left, const Gray& right);

}  // namespace judge
