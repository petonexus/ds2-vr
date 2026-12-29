// Frames as the mod would make them: pictures for each eye, drawing that has nothing to do with them, and DLSS either behind that
// drawing on the same queue or beside it on the other.
#pragma once

#include <chrono>

#include "card.h"
#include "numbers.h"
#include "upscaler.h"

namespace queues {

enum class Way {
    After,   // all on the drawing queue: the drawing, then each eye's DLSS
    Beside,  // each eye's DLSS on the compute queue while the drawing goes on
    Split,   // the drawing, then one eye's DLSS on each queue at once
};
enum class Drawing { Pixels, Triangles, Mixed };
const char* Name(Drawing drawing);

struct Shape {
    Sizes eye;
    UINT draw_width, draw_height;
    UINT triangles;  // in one unit of that kind of drawing
};

struct Plan {
    Way way = Way::After;
    UINT eyes = 1;
    Drawing drawing = Drawing::Mixed;
    UINT units = 0;  // how much of that drawing
    UINT frames = 8;
    bool pictures = false;  // read what the last frame made
};

struct Time {
    double whole = 0, drawing = 0, dlss = 0;  // us; whole is from the first list to the point where everything is there
};
struct Ran {
    std::vector<Time> times;
    std::vector<Picture> pictures;  // one for each eye
};

struct OutOfTime {};

class Bench {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr UINT kEyes = 2, kFrames = Lane::kStamps / 8;

    Bench(Card& card, Upscaler& upscaler, const Shape& shape);
    ~Bench() { Idle(); }  // nothing goes while the card is at work on it
    Bench(const Bench&) = delete;
    Bench& operator=(const Bench&) = delete;

    // From a fresh start each time, so the same plan makes the same pictures.
    Ran Run(const Plan& plan);
    UINT Units(Drawing drawing, double us);  // how many units take about that long
    void Forget();                           // gives back what DLSS holds

    void StopAt(Clock::time_point when) { end_ = when; }  // Run throws OutOfTime from then on, between two frames
    Lane& direct() { return direct_; }
    Lane& compute() { return compute_; }
    Card& card() { return card_; }

private:
    struct Eye {
        ComPtr<ID3D12Resource> colour, depth, motion, out, read;
        Card::Table table{};
        std::unique_ptr<Feature> features[2];  // on the drawing queue, on the compute queue
    };
    void Idle();
    void Need(Lane& lane, UINT which, Eye& eye);
    void Prepare(ID3D12GraphicsCommandList* list, UINT frame, UINT eyes);
    void Work(ID3D12GraphicsCommandList* list, const Plan& plan);
    void Upscale(ID3D12GraphicsCommandList* list, UINT which, UINT frame, UINT eye);

    Card& card_;
    Upscaler& upscaler_;
    const Shape shape_;
    Lane direct_, compute_;
    Eye eyes_[kEyes];
    ComPtr<ID3D12Resource> grain_, light_, surface_, depth_;
    ComPtr<ID3D12DescriptorHeap> targets_, depths_;
    Card::Table grain_table_{};
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout_{};
    Clock::time_point end_ = Clock::time_point::max();
};

}  // namespace queues
