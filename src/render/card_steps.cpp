#include "render/card_steps.h"

#include <algorithm>

namespace render {

bool CardSteps::Make(ID3D12GraphicsCommandList* list) {
    if (refused_) return false;
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;  // only to ask how fast its clock is
    const D3D12_COMMAND_QUEUE_DESC kind{list->GetType()};
    const D3D12_QUERY_HEAP_DESC clock{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kLists * kMarks, 0};
    const D3D12_HEAP_PROPERTIES readback{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC times{D3D12_RESOURCE_DIMENSION_BUFFER, 0, kLists * kMarks * sizeof(UINT64), 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                    D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    void* seen = nullptr;
    refused_ = FAILED(list->GetDevice(IID_PPV_ARGS(&device))) || FAILED(device->CreateCommandQueue(&kind, IID_PPV_ARGS(&queue))) ||
               FAILED(queue->GetTimestampFrequency(&ticks_)) || !ticks_ || FAILED(device->CreateQueryHeap(&clock, IID_PPV_ARGS(&clock_))) ||
               FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &times, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                      IID_PPV_ARGS(&times_))) || FAILED(times_->Map(0, nullptr, &seen));
    seen_ = static_cast<const UINT64*>(seen);
    return !refused_;
}

void CardSteps::Begin(ID3D12GraphicsCommandList* list, std::int64_t draw_qpc) {
    list_ = nullptr;
    if (!seen_ && !Make(list)) return;
    slot_ = (slot_ + 1) % kLists;
    Read(slot_);
    auto& tag = tags_[slot_];
    tag = {};
    if (const auto run = active_.load(std::memory_order_relaxed)) {
        const std::unique_lock lock(sample_lock_, std::try_to_lock);
        if (!lock) ++missed_;
        else if (run == active_) {
            tag = {run, used_[slot_] ? seen_[slot_ * kMarks] : 0, draw_qpc};
            ++sample_.issued;
        }
    }
    used_[slot_] = 0;
    list_ = list;
    Mark("");
}

void CardSteps::Mark(const char* step) {
    if (!list_) return;
    if (used_[slot_] >= kMarks) {
        tags_[slot_].overflow = true;
        return;
    }
    names_[slot_][used_[slot_]] = step;
    list_->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot_ * kMarks + used_[slot_]++);
}

void CardSteps::End(bool generated) {
    if (list_) tags_[slot_].generated = generated;
    if (list_) list_->ResolveQueryData(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot_ * kMarks, used_[slot_], times_.Get(), UINT64{slot_} * kMarks * sizeof(UINT64));
    list_ = nullptr;
}

void CardSteps::Forget() {
    list_ = nullptr;
    clock_.Detach(), times_.Detach();
    seen_ = nullptr;
    used_ = {}, lists_ = 0;
    taken_.clear();
    tags_ = {};
    CancelSample();
    const std::lock_guard lock(told_);
    json_ = "{}";
}

void CardSteps::Read(UINT slot) {
    const auto* at = seen_ + slot * kMarks;
    if (tags_[slot].run) Collect(slot, at);
    if (used_[slot] < 2) return;
    const auto us = [&](UINT64 from, UINT64 to) { return static_cast<float>(static_cast<double>(to - from) * 1e6 / static_cast<double>(ticks_)); };
    for (UINT i = 1; i < used_[slot]; ++i)
        if (at[i] >= at[i - 1]) taken_[names_[slot][i]].push_back(us(at[i - 1], at[i]));
    if (const auto last = at[used_[slot] - 1]; last >= at[0]) taken_["all"].push_back(us(at[0], last));
    if (++lists_ < window_) return;
    lists_ = 0;
    std::string text;
    for (auto& [step, all] : taken_) {
        std::ranges::sort(all);
        const auto whole = [&](std::size_t i) { return std::to_string(static_cast<unsigned>(all[i] + .5f)); };
        text += (text.empty() ? "{\"" : ",\"") + step + "\":[" + whole(all.size() / 10) + "," + whole(all.size() / 2) + "," + std::to_string(all.size()) + "]";
    }
    taken_.clear();
    const std::scoped_lock lock(told_);
    json_ = text.empty() ? "{}" : text + "}";
}

std::string CardSteps::Json() const {
    const std::scoped_lock lock(told_);
    return json_;
}

void CardSteps::StartSample(std::uint64_t run) {
    const std::lock_guard lock(sample_lock_);
    sample_ = {};
    sample_.rows.reserve(4096);  // a board ride at 144 Hz, allocated on the requesting thread
    sample_.run = run;
    missed_ = 0;
    active_ = run;
}

void CardSteps::StopSample() {
    const std::lock_guard lock(sample_lock_);
    active_ = 0;
}

void CardSteps::CancelSample() {
    const std::lock_guard lock(sample_lock_);
    active_ = 0;
    missed_ = 0;
    sample_ = {};
}

CardSteps::Measurement CardSteps::Sample() const {
    const std::lock_guard lock(sample_lock_);
    auto copy = sample_;
    copy.missed = missed_.load();
    return copy;
}

void CardSteps::Collect(UINT slot, const UINT64* times) {
    const auto& tag = tags_[slot];
    const std::unique_lock lock(sample_lock_, std::try_to_lock);
    if (!lock) {
        ++missed_;
        return;
    }
    if (tag.run != sample_.run) return;
    ++sample_.read;
    const auto n = used_[slot];
    // If the game discarded the command list, its readback still holds the previous
    // occupant's marks. Do not attribute those to the new camera.
    if (n < 2 || tag.overflow || !times[0] || times[0] == tag.old || !std::is_sorted(times, times + n)) {
        ++sample_.invalid;
        return;
    }
    if (sample_.rows.size() == sample_.rows.capacity()) {
        ++missed_;
        return;
    }
    const auto us = [&](UINT64 ticks) { return static_cast<float>(static_cast<double>(ticks) * 1e6 / static_cast<double>(ticks_)); };
    auto& row = sample_.rows.emplace_back();
    row.draw_qpc = tag.draw_qpc;
    row.generated = tag.generated;
    row.total_us = us(times[n - 1] - times[0]);
    row.count = n - 1;
    for (UINT i = 1; i < n; ++i) {
        row.names[i - 1] = names_[slot][i];
        row.us[i - 1] = us(times[i] - times[i - 1]);
    }
}

CardSteps& OwnSteps() {
    static CardSteps steps(270);  // three seconds of refreshes, or of pairs
    return steps;
}
CardSteps& GameSteps() {
    static CardSteps steps(90);
    return steps;
}

}  // namespace render
