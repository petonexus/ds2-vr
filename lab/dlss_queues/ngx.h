// NVIDIA's DLSS itself, called without Streamline. Built only where DS2VR_DLSS_SDK names the SDK.
#pragma once

#include <filesystem>
#include <memory>

#include "upscaler.h"

namespace queues {

// `dlss` is the folder that holds nvngx_dlss.dll, which is only read. `notes` is where NVIDIA's code may write its own files.
// The features made have to be gone before this is.
std::unique_ptr<Upscaler> StartDlss(ID3D12Device* device, const std::filesystem::path& dlss, const std::filesystem::path& notes);

}  // namespace queues
