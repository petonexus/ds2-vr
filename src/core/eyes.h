// Turns the eye poses the headset reports into eye positions in the game world.
#pragma once

#include "core/pose.h"

namespace core {

struct EyePair {
    Pose left;
    Pose right;
};

// Distance between the eyes, in metres.
float EyeSeparation(const EyePair& eyes);

// The head: halfway between the eyes, facing where the left eye faces. Some headsets cant their eyes; the caller
// keeps each eye's own orientation for drawing.
Pose HeadFromEyes(const EyePair& eyes);

// Scales the space between the eyes around the head. Above 1 the world looks smaller, below 1 it looks larger.
// Orientations do not change.
EyePair ScaleEyeSeparation(const EyePair& eyes, float scale);

}  // namespace core
