// How long each step of the mod keeps the card, by timestamps between the steps of a list.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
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
    void Begin(ID3D12GraphicsCommandList* list);
    void Mark(const char* step);  // what was recorded since the mark before belongs to it. A literal
    void End();
    // The card may still write the last of them: they stay for the rest of the game.
    void Forget();

    // Of the last `window` lists, for each step: the low tenth and the median in microseconds, and how often it ran. The card divides its time
    // between queues when it is full, and a step then takes as much longer: the low tenth is nearer to the work itself.
    std::string Json() const;

private:
    bool Make(ID3D12GraphicsCommandList* list);
    void Read(UINT slot);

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
