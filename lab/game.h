// What the stand-in for the game shares with the mod and the tests that use it.
#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <string>

namespace fakegame {

// Shared memory the game writes and tests read: what it does, told without any help from the mod.
struct State {
    std::atomic<std::uint64_t> turns;   // of the main loop
    std::atomic<std::uint64_t> frames;  // calls of the game's own GameFrame; as many as turns, whatever the mod does
    std::atomic<double> longest_ms;     // between two turns, since a reader last put 0 here
    std::atomic<float> head_height;     // what GameHeadHeight answered last
    std::atomic<std::uintptr_t> counter;
    std::atomic<unsigned> setting;
    std::atomic<bool> offline;
    std::atomic<bool> chord;
    std::atomic<bool> pause_pad, paused;
    std::atomic<std::uint64_t> pad_axes;
    std::atomic<unsigned> pad_buttons;  // as the game reads them, the D-pad among them
    std::atomic<DWORD> pad_result, pad_packet, pad_neutral_packet;
    std::atomic<std::uintptr_t> presentation_window;
    std::atomic<bool> presentation_begin, presentation_pause, presentation_paused;
    std::atomic<bool> presentation_end, presentation_ended;  // release the swapchain while the host is still running
    std::atomic<unsigned> presentation_resize;  // 1: inherit the queue, 2: pass explicit queues
    std::atomic<std::uint64_t> presentations;
    std::array<std::atomic<std::uint64_t>, 512> accepted_frames;
    std::atomic<bool> quit;             // a reader sets it to close the game
};

inline std::uint64_t PadAxes(SHORT lx, SHORT ly, SHORT rx, SHORT ry) {
    return std::bit_cast<std::uint64_t>(std::array{lx, ly, rx, ry});
}

inline std::wstring StateName(DWORD process) { return L"Local\\ds2vr-fake-game-" + std::to_wstring(process); }

// The functions a mod can hook. The program exports them, so nobody needs an address.
//   void GameFrame(ID3D12Device*, ID3D12CommandQueue*, ID3D12Resource* screen)   once a frame, before it is presented
//   float GameHeadHeight(float metres)                                           how high the camera stands
inline constexpr char kFrame[] = "GameFrame";
inline constexpr char kHeadHeight[] = "GameHeadHeight";

}  // namespace fakegame
