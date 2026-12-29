#pragma once

namespace ds2vr {

// Development host only. Call off the loader lock before accepting commands or starting the mod.
void StartPresentProbe();
void TendPresentProbe();

}  // namespace ds2vr
