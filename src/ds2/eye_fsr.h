// The simulator's audit is independent of the native pair implementation used by the player.
#pragma once

#include <windows.h>

#include <string>

#include "core/live.h"
#include "core/memory_state.h"
#include "decima/dlss.h"
#include "decima/fsr_choice.h"
#include "decima/sky_motion.h"
#include "ds2/pair_path.h"

namespace ds2::fsr {

// A failed check is terminal for this player process. Callers use the reason to stop VR and suppress retries.
void PlayerGraphicsReady(bool protected_settings) noexcept;
bool BeginPlayer(ID3D12Device* device, LUID headset, std::string& error);
void CheckPresentDevice(ID3D12Device* device) noexcept;
bool Player() noexcept;
bool PairReady(std::uint64_t draw) noexcept;
const char* PlayerFailure() noexcept;
void RefusePlayer(const char* reason) noexcept;  // string literals only

bool Room(const std::optional<core::CardMemory>& sample, std::uint64_t reserve) noexcept;
void Audit(const live::Host& host);
void Observe(const live::Host& host, const void* upscaler, const decima::dlss::Arguments& arguments, decima::dlss::Size drawn);
void Remember(std::uint64_t id, const decima::sky::Stereo& camera, const decima::dlss::Constants& constants, bool reset);
bool Try(const live::Host& host, const void* upscaler, const decima::dlss::Arguments& args, decima::dlss::Size drawn,
         NativeEvaluation& trace);
void Rest(const live::Host& host, bool leaving);
void Forget(const live::Host& host);

}  // namespace ds2::fsr
