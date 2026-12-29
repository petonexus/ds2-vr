// A window on the desktop that shows one eye as a steady camera would see it, for a program that records windows. It draws on a
// thread and a graphics device of its own, at an even pace, and never waits for the game or keeps it waiting.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "render/record_stage.h"

namespace render {

class RecordWindow {
public:
    static constexpr UINT kWidth = 2560, kHeight = 1440;
    static constexpr wchar_t kTitle[] = L"DS2 VR recording", kClass[] = L"ds2vr_recording";

    struct Counts {
        std::atomic<bool> open = false;
        std::atomic<std::uint64_t> copied = 0, skipped = 0;  // pictures handed over, and those that found no place
        std::atomic<std::uint64_t> drawn = 0, late = 0;       // frames of the window, and those that came after their time
        std::atomic<std::uint64_t> pulled = 0;                // frames that the side of the picture kept from the calm look
        std::atomic<std::uint64_t> work_us = 0;               // time that the frames took on this thread
    };

    // `wanted` is asked on the window's thread before each frame: the window is there while it says yes.
    RecordWindow(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, UINT eye_width, UINT eye_height,
                 std::function<bool()> wanted, std::function<void(const std::string&)> log, Counts& counts);
    ~RecordWindow();
    RecordWindow(const RecordWindow&) = delete;
    RecordWindow& operator=(const RecordWindow&) = delete;

    // On the thread that draws the eyes. None of these waits. Where the head really was at `time`, by the headset's clock.
    void Look(core::Quat look, double time, std::uint64_t epoch);
    // Copies the left eye while the window is open. Submitted follows it, once the list was submitted or was not.
    void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* eyes, const RecordPicture& picture);
    void Submitted(bool ran);

private:
    struct Sample {
        core::Quat look;
        double time, arrived;
        std::uint64_t epoch;
    };
    struct Screen;

    static int Contained(RecordWindow* self) noexcept;  // Run, with a fault that stays on this thread
    void Run();
    bool Show(std::string& error);
    void Follow(core::SteadyLook& steady);
    bool Hold();  // the stage, once the eyes' thread is out of it

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    const DXGI_FORMAT format_;
    const UINT eye_width_, eye_height_;
    const std::function<bool()> wanted_;
    const std::function<void(const std::string&)> log_;
    Counts& counts_;

    // Held by the eyes' thread from Copy to Submitted. It only ever tries: while the window comes or goes there is no copy.
    std::atomic_flag using_stage_{};
    std::unique_ptr<RecordStage> stage_;
    RecordStage* copying_ = nullptr;  // the eyes' thread's own, from Copy to Submitted: the window may give the stage up meanwhile

    std::array<Sample, 64> samples_{};  // one writer, one reader
    std::atomic<std::uint64_t> given_ = 0, taken_ = 0;
    std::atomic<bool> stop_ = false;
    std::thread thread_;
};

}  // namespace render
