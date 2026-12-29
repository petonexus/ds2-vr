// The game's interface as a picture on the graphics card: the texture that InterfaceComposite lays over the frame. DS2
// 1.10.89.0, see the hook map.
#pragma once

#include <cstdint>
#include <optional>

struct ID3D12Resource;

namespace decima {

struct InterfaceResource {
    ID3D12Resource* resource;  // not held: take a reference at once, on the thread that lays the interface
    std::uint32_t home;        // the D3D12_RESOURCE_STATES the game leaves it in at the end of each of its command lists
};

// The resource behind a texture of the game. `frame` picks one of the two that a texture may keep, one for each frame,
// and is needed only then. Nothing when the texture cannot be read.
std::optional<InterfaceResource> ReadInterface(const void* texture, std::optional<std::uint32_t> frame) noexcept;

// `composite` is where this build has InterfaceComposite.
bool InterfaceKnown(const void* composite) noexcept;

// The renderer's count of frames, with a known composite. Nothing either while the mod starts, before there is a renderer.
std::optional<std::uint32_t> RenderFrame(const void* composite) noexcept;

}  // namespace decima
