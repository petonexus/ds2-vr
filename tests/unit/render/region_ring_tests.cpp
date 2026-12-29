// The box of the game's texture where the subtitles are: copied exactly, left as it was, and said to hold text or not.
// The GPU is held back on purpose where the test needs it late. Software D3D12.
#include "render/region_ring.h"

#include <chrono>
#include <future>
#include <thread>

#include "core/prompt.h"
#include "core/wrist.h"
#include "region_bench.h"
#include "../../scene_choice_image.h"

using namespace bench;
using render::Holds;

namespace {

constexpr UINT kWidth = 64, kHeight = 32;
constexpr core::PixelRect kFirst{8, 4, 40, 10}, kSecond{8, 18, 40, 10};
constexpr auto kShaderRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
using Clock = std::chrono::steady_clock;

bool Inside(const core::PixelRect& box, UINT x, UINT y) {
    return x >= box.left && x < box.left + box.width && y >= box.top && y < box.top + box.height;
}

// Opaque noise, so a copy from the wrong place shows. Both boxes are see-through, and one has a line of text in it: two
// rows of 32 pixels, half transparent.
std::vector<Pixel> Game(const core::PixelRect& with_text) {
    std::vector<Pixel> pixels;
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const bool line = x >= with_text.left + 4 && x < with_text.left + 36 && (y == with_text.top + 3 || y == with_text.top + 4);
            const bool seen_through = Inside(kFirst, x, y) || Inside(kSecond, x, y);
            pixels.push_back(line ? Bytes(100, 60, 20, 128) : seen_through ? Bytes(0, 0, 0, 0) : Bytes(x * 4 + 1, y * 8 + 2, 77, 255));
        }
    }
    return pixels;
}

// A prompt as the game draws one, in a picture of 64 by 32: a button's icon of 14 pixels, the action's name of 12 beside
// it, and a line of 60 through both.
std::vector<Pixel> Prompt() {
    std::vector<Pixel> pixels;
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const bool icon = x >= 10 && x < 24 && y >= 4 && y < 18;
            const bool name = x >= 28 && x < 40 && y >= 8 && y < 16;
            const bool line = y == 11 && x >= 2 && x < 62;
            pixels.push_back(icon || name || line ? Bytes(200, 200, 200, 255) : Bytes(0, 0, 0, 0));
        }
    }
    return pixels;
}

std::vector<Pixel> Cut(const std::vector<Pixel>& game, const core::PixelRect& box) {
    std::vector<Pixel> cut;
    for (UINT y = box.top; y < box.top + box.height; ++y) {
        for (UINT x = box.left; x < box.left + box.width; ++x) cut.push_back(game[y * kWidth + x]);
    }
    return cut;
}

// The off-strip labels come from a wider readback, never a wider overlay texture.
void Choice(Gpu& gpu) {
    using namespace std::chrono_literals;
    constexpr UINT width = 1283, height = 720;  // both copies need row padding
    const auto strip = core::PromptRect(width, height);
    fixture::SceneChoiceImage caption(width, height);
    caption.Label(caption.x, caption.y, caption.kWhite);
    const auto words = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, width, caption.pixels, kShaderRead);
    fixture::SceneChoiceImage image(width, height);
    image.Pad();
    const auto pad = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, width, image.pixels, kShaderRead);
    image.Four();
    const auto answers = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, width, image.pixels, kShaderRead);
    std::string error;
    auto ring = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Prompt);
    Must(!!ring, "a ring for scene choices");
    const auto sample = [&](ID3D12Resource* source, bool scene) {
        if (ring->reads()) std::this_thread::sleep_for(110ms);
        const auto before = ring->reads();
        Must(ring->Push(source, kShaderRead, strip, false, 0, {}, scene), "submit the prompt region");
        gpu.Wait();
        ring->Poll();
        Check(ring->reads() == before + 1, "one read per sample, including the wider check");
        return ring->Newest();
    };
    Check(!sample(answers.Get(), false).detached, "exploration never requests a scene change");
    auto text = sample(words.Get(), true);
    Check(text.box.width > text.box.height * 2 && !text.detached, "a central caption alone stays in the prompt strip");
    text.picture.reset();
    auto icon = sample(answers.Get(), true);
    Check(icon.holds == Holds::Text && icon.box.width && icon.crop_content && !icon.detached,
          "a word across the centre cannot cause a wider read on the following frame");
    auto wide = sample(answers.Get(), true);
    Check(wide.detached && wide.box == icon.box && wide.crop_content == icon.crop_content && wide.picture->id > icon.picture->id,
          "the next sample identifies the two missing labels without moving the icon");
    Check(wide.picture->width == strip.width && wide.picture->texture_width == strip.width &&
              wide.picture->texture_height == strip.height, "the display copy keeps its size");
    const auto displayed = gpu.Read(wide.picture->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    bool same = displayed.size() == strip.width * strip.height;
    for (unsigned y = 0; same && y < strip.height; ++y)
        for (unsigned x = 0; x < strip.width; ++x)
            same &= displayed[y * strip.width + x] == image.pixels[(y + strip.top) * width + x + strip.left];
    Check(same, "the wider readback does not shift the visible pixels");
    icon.picture.reset();
    auto alone = sample(pad.Get(), true);
    Check(!alone.detached && alone.box == wide.box && alone.crop_content == wide.crop_content && wide.detached,
          "external words can change while the visible box stays identical and an older snapshot is held");
    wide.picture.reset();
    Check(sample(answers.Get(), true).detached, "the answers can reappear");
    Check(!sample(answers.Get(), false).detached, "leaving the scene forgets the external words");
}

}  // namespace

int main() {
    Gpu gpu;
    Choice(gpu);
    BarrierSpy spy(gpu);
    const auto text_first = Game(kFirst);
    const auto source = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, text_first, kShaderRead);
    std::string error;
    auto ring = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error);
    Check(ring && !ring->Newest().picture && ring->Newest().holds == Holds::Unknown && ring->Newest().box == core::PixelRect{},
          "an empty ring has nothing to show, and no box");

    spy.seen.clear();
    Check(ring->Push(source.Get(), kShaderRead, kFirst), "take the box with the text");
    gpu.Wait();
    const auto held = ring->Newest();
    Check(held.picture && held.picture->id == 1 && held.picture->width == 40 && held.picture->height == 10 &&
              held.picture->texture->GetDesc().Format == DXGI_FORMAT_R8G8B8A8_TYPELESS,
          "the copy is the size of the box, and can be read as it is and as sRGB");
    D3D12_RESOURCE_STATES left{};
    Check(spy.Follows(source.Get(), kShaderRead, left) && left == kShaderRead && spy.Count(source.Get()) == 2,
          "the source is in COPY_SOURCE for the copy only, and is as it was after it");
    Check(spy.Count(held.picture->texture.Get()) == 0,
          "reading the source directly leaves the ring texture in COPY_DEST without extra barriers");
    Check(gpu.Read(held.picture->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == Cut(text_first, kFirst),
          "the copy holds exactly the box");
    Check(held.holds == Holds::Unknown && ring->reads() == 1, "the first push asks, and nothing is known before the answer");
    Check(ring->Push(source.Get(), kShaderRead, kFirst, false, 0, {77}) && ring->Newest().holds == Holds::Text,
          "the answer comes with the next push: it holds text");
    Check(ring->Newest().picture->head.serial == 77 && held.picture->head.serial == 0, "each copy keeps the head of its own frame");

    // Whatever state the source is in, it is in the same one afterwards, and in COPY_SOURCE it is not asked to change.
    spy.seen.clear();
    auto in = kShaderRead;
    for (const auto state : {D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE,
                             D3D12_RESOURCE_STATE_COMMON, kShaderRead}) {
        gpu.Barrier(source.Get(), in, state);
        gpu.Finish();
        in = state;
        const auto seen = spy.Count(source.Get());
        Must(ring->Push(source.Get(), state, kFirst), "a source in any state");
        gpu.Wait();
        Must(spy.Count(source.Get()) == seen + (state == D3D12_RESOURCE_STATE_COPY_SOURCE ? 0 : 2), "two barriers, and none in COPY_SOURCE");
    }
    Check(spy.Follows(source.Get(), kShaderRead, left) && left == kShaderRead,
          "five pushes of five states: every transition starts where the one before it ended");

    const auto before = ring->reads();
    const auto began = Clock::now();
    Check(ring->Push(source.Get(), kShaderRead, kSecond) && ring->Newest().holds == Holds::Unknown && ring->reads() == before + 1,
          "another box is not known to hold anything until it is read");
    gpu.Wait();
    Check(ring->Push(source.Get(), kShaderRead, kSecond) && ring->Newest().holds == Holds::Nothing, "a see-through box holds nothing");
    Check(gpu.Read(ring->Newest().picture->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == Cut(text_first, kSecond),
          "and its copy is exactly that box");
    for (int i = 0; i < 20; ++i) {
        gpu.Wait();
        Must(ring->Push(source.Get(), kShaderRead, kSecond), "a push every moment");
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count();
    Check(static_cast<long long>(ring->reads() - before) <= 1 + elapsed / 100, "but it is read about ten times a second, not at every push");

    const auto text_second = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, Game(kSecond), kShaderRead);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    gpu.Wait();
    const auto read = ring->reads();
    Check(ring->Push(text_second.Get(), kShaderRead, kSecond) && ring->reads() == read + 1 && ring->Newest().holds == Holds::Nothing,
          "a tenth of a second later it is read again, and until the answer the old one stands");
    gpu.Wait();
    Check(ring->Push(text_second.Get(), kShaderRead, kSecond) && ring->Newest().holds == Holds::Text, "the same box, new words");

    const auto bgra = gpu.Picture(DXGI_FORMAT_B8G8R8A8_UNORM, kWidth, text_first, kShaderRead);
    Check(ring->Push(bgra.Get(), kShaderRead, kFirst), "a picture of another format");
    gpu.Wait();
    Check(ring->Push(bgra.Get(), kShaderRead, kFirst) && ring->Newest().holds == Holds::Text &&
              ring->Newest().picture->texture->GetDesc().Format == DXGI_FORMAT_B8G8R8A8_TYPELESS,
          "blue first reads the same: the alpha is last in both");
    for (const auto format : {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM}) {
        const auto other = gpu.Texture(format, kWidth, kHeight, D3D12_RESOURCE_FLAG_NONE, kShaderRead);
        const auto reads = ring->reads();
        Check(ring->Push(other.Get(), kShaderRead, kFirst), "a picture that is not 8 bits in four channels");
        gpu.Wait();
        Check(ring->Push(other.Get(), kShaderRead, kFirst) && ring->Newest().holds == Holds::Unknown && ring->reads() == reads,
              "is copied, and never read");
    }

    gpu.Wait();
    const auto pushed = ring->pushed(), skipped = ring->skipped();
    gpu.Wait();
    ComPtr<ID3D12Fence> gate;
    gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate));
    gpu.queue->Wait(gate.Get(), 1);  // from here on the GPU does nothing until the gate opens
    unsigned taken = 0;
    for (int i = 0; i < 10; ++i) taken += ring->Push(source.Get(), kShaderRead, kFirst);
    Check(taken == 3 && ring->pushed() == pushed + 3 && ring->skipped() == skipped + 7 && ring->Newest().picture->id == pushed + 3,
          "with one held and the GPU late, three more fit and the rest are skipped without waiting");
    Check(ring->Newest().holds == Holds::Unknown, "and an answer that has not come back is not guessed");
    gate->Signal(1);
    gpu.Wait();

    // The corner is opaque, so it holds text. Its answer is on the way while another box is pushed.
    constexpr core::PixelRect kCorner{0, 0, 16, 8};
    gpu.queue->Wait(gate.Get(), 2);
    Check(ring->Push(source.Get(), kShaderRead, kCorner) && ring->Newest().picture->width == 16 && held.picture->width == 40,
          "a new size of the box gets a texture of its own, and the one that is held stays");
    Must(ring->Push(source.Get(), kShaderRead, kSecond), "another box, before the GPU has answered");
    gate->Signal(2);
    gpu.Wait();
    Check(ring->Push(source.Get(), kShaderRead, kSecond) && ring->Newest().holds == Holds::Unknown,
          "a late answer about the corner says nothing about the second box");
    gpu.Wait();
    Must(ring->Push(source.Get(), kShaderRead, kSecond) && ring->Newest().holds == Holds::Nothing, "the second box is known to hold nothing");
    const auto newest = ring->Newest().picture->id;
    gpu.Wait();
    Check(!ring->Push(nullptr, kShaderRead, kFirst) && !ring->Push(source.Get(), kShaderRead, {0, 0, 0, 8}) &&
              !ring->Push(source.Get(), kShaderRead, {40, 0, 40, 8}) && !ring->Push(source.Get(), kShaderRead, {0, 28, 8, 8}) &&
              ring->Newest().picture->id == newest && ring->Newest().holds == Holds::Nothing,
          "no picture, an empty box, a box beyond the edge: none of them is a push, and none makes the ring forget");

    // A ring that is asked for the box of what is lit in it: the icon and the name, without the line the game draws through.
    constexpr core::PixelRect kBand{0, 0, kWidth, kHeight};
    const auto prompt = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, Prompt(), kShaderRead);
    auto boxed = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Prompt);
    Must(boxed != nullptr, error.c_str());
    Check(ring->Newest().box == core::PixelRect{}, "a ring that is not asked for a box never has one");
    Must(boxed->Push(prompt.Get(), kShaderRead, kBand), "the band of a prompt");
    gpu.Wait();
    Check(boxed->Newest().holds == Holds::Unknown && boxed->Newest().box == core::PixelRect{}, "and no box before the answer");
    Must(boxed->Push(prompt.Get(), kShaderRead, kBand), "the band of a prompt again");
    Check(boxed->Newest().holds == Holds::Text && boxed->Newest().box == core::PixelRect{9, 3, 32, 16},
          "the answer brings the box of the icon and the name, 30 by 14 pixels and a twelfth of that height around them");
    gpu.Wait();  // on a slow machine that push asked again, and a push with an answer on its way copies nothing
    // Hold the producer inside Push while a second thread reads the prompt. The timeout only breaks a deadlock.
    const auto shown = boxed->Newest();
    std::future<render::RegionNewest> during;
    bool ready = false;
    spy.at_barrier = [&] {
        if (during.valid()) return;
        during = std::async(std::launch::async, [&] { return boxed->Newest(shown); });
        ready = during.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    };
    Must(boxed->Push(prompt.Get(), kShaderRead, kFirst), "a part of the picture instead of the band");
    spy.at_barrier = {};
    Check(ready, "a headset read finishes before the producer can release its lock");
    const auto busy = during.get();
    Check(busy.picture == shown.picture && busy.holds == shown.holds && busy.box == shown.box,
          "while the crop changes, keep the previous picture, text verdict and crop together");
    Check(boxed->Newest().holds == Holds::Unknown && boxed->Newest().box == core::PixelRect{},
          "a box of another size is not given the box of the one before it");
    gpu.Wait();
    Must(boxed->Push(prompt.Get(), kShaderRead, kFirst), "that part again");
    Check(boxed->Newest().holds == Holds::Text && boxed->Newest().box == core::PixelRect{},
          "and where everything that is lit is a long stroke there is no box to show");
    auto noise = Prompt();
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            if (y != 11 && y != 12) noise[y * kWidth + x] = Bytes(0, 0, 0, 0);
        }
    }
    const auto specks = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, noise, kShaderRead);
    Must(boxed->Push(specks.Get(), kShaderRead, kBand), "a rule with fewer than 48 other pixels");
    gpu.Wait();
    Must(boxed->Push(specks.Get(), kShaderRead, kBand), "the same rule again");
    Check(boxed->Newest().box == core::PixelRect{}, "the rule cannot make scattered dots count as a prompt");
    const auto blank = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, std::vector<Pixel>(kWidth * kHeight), kShaderRead);
    // Keep sampling a fully hidden subtitle band. A positive verdict still gets fresh colour on the collecting push.
    auto speech = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Subtitles);
    Must(speech && speech->Push(blank.Get(), kShaderRead, kBand, true), "prime a subtitle band");
    gpu.Wait();
    Must(speech->Push(blank.Get(), kShaderRead, kBand, true), "collect the initial blank verdict");
    gpu.Wait();
    Check(speech->Newest().picture && speech->Newest().holds == Holds::Nothing, "retain a picture for sizing prompts");
    const auto old_count = speech->pushed();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    Must(speech->Push(blank.Get(), kShaderRead, kBand, false), "a subtitle panel can still be fading");
    gpu.Wait();
    Check(speech->pushed() == old_count + 1, "a fading panel still receives its colour");
    const auto visible = speech->Newest().picture;
    const auto read_count = speech->reads(), colour_count = speech->pushed();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    spy.seen.clear();
    Must(speech->Push(prompt.Get(), kShaderRead, kBand, true), "sample new letters with the subtitle panel dark");
    gpu.Wait();
    Check(speech->reads() == read_count + 1 && speech->pushed() == colour_count &&
              speech->Newest().picture == visible && speech->Newest().holds == Holds::Nothing,
          "a hidden subtitle probe reads the band without publishing a redundant colour copy");
    Check(spy.Follows(prompt.Get(), kShaderRead, left) && left == kShaderRead && spy.Count(prompt.Get()) == 2,
          "readback alone restores the source state");
    Must(speech->Push(prompt.Get(), kShaderRead, kBand, true), "collect the positive probe on the next push");
    gpu.Wait();
    const auto returned = speech->Newest();
    Check(returned.holds == Holds::Text && returned.picture && returned.picture != visible &&
              speech->pushed() == colour_count + 1 &&
              gpu.Read(returned.picture->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == Prompt(),
          "the first positive verdict carries the new subtitle pixels");
    Must(speech->Push(blank.Get(), kShaderRead, kFirst, true), "another subtitle extent starts with a colour picture");
    gpu.Wait();
    Check(speech->Newest().picture->width == kFirst.width && speech->Newest().holds == Holds::Unknown,
          "a resize cannot inherit the old detection-only path");

    auto quiet = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Prompt);
    Must(quiet && quiet->Push(blank.Get(), kShaderRead, kBand), "sample a blank prompt");
    gpu.Wait();
    quiet->Push(blank.Get(), kShaderRead, kBand);
    Check(quiet->Newest().holds == Holds::Nothing && quiet->pushed() == quiet->reads(),
          "while the prompt stays blank only the samples need a GPU copy");
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    Must(quiet->Push(prompt.Get(), kShaderRead, kBand), "the next sample is taken on time");
    gpu.Wait();
    Must(quiet->Push(prompt.Get(), kShaderRead, kBand), "a prompt comes back on the next sample");
    Check(quiet->Newest().box.width == 32 && quiet->pushed() == quiet->reads(), "no delay or unsampled copy on return");
    const auto paired = quiet->Newest();
    Must(quiet->Push(blank.Get(), kShaderRead, kBand), "a new frame while the previous box is still current");
    gpu.Wait();
    const auto next = quiet->Newest();
    Check(next.box.width == 0 || next.picture == paired.picture, "a previous crop is never paired with a different picture");

    auto stable_prompt = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Prompt);
    const auto read_prompt = [&](ID3D12Resource* picture) {
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        Must(stable_prompt->Push(picture, kShaderRead, kBand), "sample the prompt for composition");
        gpu.Wait();
        stable_prompt->Poll();
        return stable_prompt->Newest();
    };
    auto first_prompt = read_prompt(prompt.Get());
    auto same_prompt = read_prompt(prompt.Get());
    Check(first_prompt.crop_content && same_prompt.picture->id > first_prompt.picture->id &&
              same_prompt.crop_content == first_prompt.crop_content,
          "a new source sample can keep the identical crop's composition identity");
    first_prompt.picture.reset();
    same_prompt.picture.reset();
    auto different_pixels = Prompt();
    different_pixels[0] = Bytes(12, 1, 6, 0);  // outside the cropped image, transparent
    const auto outside = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, different_pixels, kShaderRead);
    auto same_crop = read_prompt(outside.Get());
    Check(same_crop.box == first_prompt.box && same_crop.crop_content == first_prompt.crop_content,
          "changes outside the drawn crop need no new overlay draw");
    same_crop.picture.reset();
    Check(Inside(first_prompt.box, 14, 8), "the changed icon pixel is inside the drawn crop");
    different_pixels[8 * kWidth + 14] = Bytes(200, 200, 200, 254);
    const auto inside = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth, different_pixels, kShaderRead);
    auto changed = read_prompt(inside.Get());
    Check(changed.box == first_prompt.box && changed.crop_content && changed.crop_content != first_prompt.crop_content,
          "even an alpha-only change in the crop must render new pixels");
    changed.picture.reset();
    const auto new_format = gpu.Picture(DXGI_FORMAT_B8G8R8A8_UNORM, kWidth, different_pixels, kShaderRead);
    const auto reformatted = read_prompt(new_format.Get());
    Check(reformatted.crop_content && reformatted.crop_content != changed.crop_content, "a format change invalidates the crop identity");

    auto wrist = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Wrist);
    Must(wrist && wrist->Push(prompt.Get(), kShaderRead, kBand), "a wrist picture");
    gpu.Wait();
    Check(wrist->reads() == 0 && wrist->pushed() == 1, "the wrist makes no CPU readback just to draw its picture");
    Must(wrist->Push(blank.Get(), kShaderRead, kBand), "look at the watch while the game draws nothing");
    gpu.Wait();
    Must(wrist->Push(blank.Get(), kShaderRead, kBand), "collect the empty wrist sample");
    Check(wrist->Newest().holds == render::Holds::Nothing, "an empty wrist region takes no space beside a notice");
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    Must(wrist->Push(prompt.Get(), kShaderRead, kBand), "a notice arrives while looking");
    gpu.Wait();
    Must(wrist->Push(prompt.Get(), kShaderRead, kBand), "collect the visible wrist sample");
    Check(wrist->Newest().holds == render::Holds::Text, "the new notice can take its place");

    const auto wash = gpu.Picture(DXGI_FORMAT_R8G8B8A8_UNORM, kWidth,
                                  std::vector<Pixel>(kWidth * kHeight, Bytes(42, 110, 180, 255)), kShaderRead);
    auto objective = render::RegionRing::Create(gpu.device.Get(), gpu.queue.Get(), error, render::RegionUse::Wrist);
    constexpr unsigned objective_tag = 64 + core::WristReader::kObjectives;
    Must(objective && objective->Push(wash.Get(), kShaderRead, kBand, false, objective_tag), "sample the objective area");
    gpu.Wait();
    objective->Poll();
    Check(objective->Newest().holds == Holds::Nothing, "a colour wash is empty only for the objective area");
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    Must(objective->Push(prompt.Get(), kShaderRead, kBand, false, objective_tag), "sample fresh native glyphs");
    gpu.Wait();
    objective->Poll();
    const auto words = objective->Newest();
    Check(words.holds == Holds::Text && words.picture && words.picture->tag == objective_tag &&
              gpu.Read(words.picture->texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST) == Prompt(),
          "the objective verdict still cites its own unchanged pixels");
    Must(objective->Push(wash.Get(), kShaderRead, kFirst, false, 97), "move from the objective area into the grid");
    gpu.Wait();
    objective->Poll();
    Check(objective->Newest().holds == Holds::Text, "a general HUD crop keeps the ordinary readback rule");
}
