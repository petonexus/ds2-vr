// How long each step of the mod keeps the card, by timestamps between the steps of a list.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace render {

class CardSteps {
public:
    static constexpr UINT kLists = 32, kMarks = 24;  // the card is never this many lists behind
    explicit CardSteps(UINT window) : window_(window) {}

    // On the thread that records the lists, one list after the other. Without a clock on the card nothing is told and nothing else changes.
    void Begin(ID3D12GraphicsCommandList* list, std::int64_t draw_qpc = 0);
    void Mark(const char* step);  // what was recorded since the mark before belongs to it. A literal
    void End(bool generated = false);
    // The card may still write the last of them: they stay for the rest of the game.
    void Forget();

    // Of the last `window` lists, for each step: the low tenth and the median in microseconds, and how often it ran. The card divides its time
    // between queues when it is full, and a step then takes as much longer: the low tenth is nearer to the work itself.
    std::string Json() const;

    // A development trial can ask for a window shorter than the rolling report.
    // Tag at recording time, not when a slot comes around for reading 32 lists later.
    struct TimedList {
        std::int64_t draw_qpc = 0;  // the source camera, if known; never a GPU timestamp
        bool generated = false;
        float total_us = 0;
        UINT count = 0;
        std::array<const char*, kMarks> names{};
        std::array<float, kMarks> us{};
    };
    struct Measurement {
        std::uint64_t run = 0, issued = 0, read = 0, invalid = 0, missed = 0;
        std::vector<TimedList> rows;
    };
    void StartSample(std::uint64_t run);
    void StopSample();  // pending lists keep their tags
    void CancelSample();  // closing VR invalidates even pending lists, without touching the live query heap
    bool capturing() const { return active_.load(std::memory_order_relaxed) != 0; }
    Measurement Sample() const;

private:
    bool Make(ID3D12GraphicsCommandList* list);
    void Read(UINT slot);
    void Collect(UINT slot, const UINT64* times);

    struct Tag {
        std::uint64_t run = 0, old = 0;
        std::int64_t draw_qpc = 0;
        bool generated = false, overflow = false;
    };
    std::array<Tag, kLists> tags_{};
    std::atomic<std::uint64_t> active_{0}, missed_{0};
    mutable std::mutex sample_lock_;
    Measurement sample_;

    const UINT window_;
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> clock_;
    Microsoft::WRL::ComPtr<ID3D12Resource> times_;
    const UINT64* seen_ = nullptr;  // times_, mapped for as long as it is there
    UINT64 ticks_ = 0;              // a second
    bool refused_ = false;
    ID3D12GraphicsCommandList* list_ = nullptr;
    UINT slot_ = 0, lists_ = 0;
    std::array<UINT, kLists> used_{};
    std::array<std::array<const char*, kMarks>, kLists> names_{};
    std::map<std::string, std::vector<float>> taken_;
    mutable std::mutex told_;
    std::string json_ = "{}";
};

CardSteps& OwnSteps();   // of the lists that draw a refresh for the headset
CardSteps& GameSteps();  // of what the mod adds around the game's DLSS

}  // namespace render
