// Where a mod gets every picture the game shows: a function of the host that does nothing by itself, to be hooked.
#pragma once

#include "core/live.h"

namespace ds2vr {

void CallPresented(const live::Presented& picture);
void* PresentedPlace();

}  // namespace ds2vr
