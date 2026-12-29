// The game's subtitles in the headset. The game lays its interface over the whole picture, which would give each eye half
// of it, so while both eyes are drawn the interface is left out, and its subtitles are shown on a small panel of their own.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "core/live.h"

namespace ds2 {

void StartSubtitles(const live::Host& host);
void StopSubtitles();
bool ForgetInterface();  // drop the held texture between sessions without changing a pending picture request

// On the thread that lays the interface over the frame, while both eyes are drawn: the interface of this frame.
void OfferInterface(const void* texture);
// The resolved interface, with the state to restore after copying the HUD.
void OfferInterface(ID3D12Resource* picture, D3D12_RESOURCE_STATES state);

struct InterfaceShot {
    Microsoft::WRL::ComPtr<ID3D12Resource> picture;
    D3D12_RESOURCE_STATES state;  // the one it is in between two command lists of the game
    std::uint64_t composite = 0;
    bool OnDevice(ID3D12Device* device) const;
};
// The interface offered since the last time this was asked, if any; none offered, the last one, which the game keeps
// drawing while it shows its screen. Set fresh when an offer arrived. On the thread that shows the frame.
std::optional<InterfaceShot> TakeInterface(bool& fresh);

// On the thread that shows the frame, after it is shown: copies the whole interface when `hud save` waits for it.
void ServeHudPicture(const live::Presented& picture);
// `hud save NAME`: the next composited interface as PNG with alpha in `folder`. It may show the story's text and stays
// on this PC. One line of JSON.
bool HudCommand(std::string_view request, const wchar_t* folder, char* answer, std::size_t size);

}  // namespace ds2
