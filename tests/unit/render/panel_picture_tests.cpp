// The panel's picture: what Dear ImGui laid out, drawn on the image that the headset gives, in sRGB and plain formats. The
// colours and the alpha, a background that stays see-through, a font atlas that grows, lists waiting behind a busy queue.
// Software D3D12.
#include "render/panel_picture.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "imgui.h"
#include "region_bench.h"
#include "render/gpu_work.h"
#include "render/panel_fonts.h"

using namespace bench;

namespace {

constexpr UINT kWidth = 256, kHeight = 160;
constexpr int kLeft = 32, kTop = 24, kSide = 128, kHigh = 96;  // the window: nothing is drawn outside it
constexpr int kType = 56;                                      // from this row of the window down is the type, above it the rect
constexpr int kRectWide = 48, kRectHigh = 32;
constexpr auto kTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
constexpr int kShift[4]{IM_COL32_R_SHIFT, IM_COL32_G_SHIFT, IM_COL32_B_SHIFT, IM_COL32_A_SHIFT};

using Rgba = std::array<unsigned, 4>;

float Decode(unsigned code) {
    const float c = code / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

unsigned Encode(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return static_cast<unsigned>(std::lround(255 * (c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f)));
}

bool Srgb(DXGI_FORMAT format) { return format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; }

// The four channels of a pixel, red first, whichever way the image keeps them.
Rgba Channels(Pixel pixel, bool blue_first) {
    return {Channel(pixel, blue_first ? 2 : 0), Channel(pixel, 1), Channel(pixel, blue_first ? 0 : 2), Channel(pixel, 3)};
}

// What the rect holds: its colour times its alpha, premultiplied, in the codes of the image. An sRGB image holds light, so
// the multiplication is in light there.
Rgba Expected(ImU32 colour, bool encoded) {
    const unsigned alpha = (colour >> IM_COL32_A_SHIFT) & 0xff;
    Rgba want{};
    for (int i = 0; i < 3; ++i) {
        const unsigned code = (colour >> kShift[i]) & 0xff;
        want[i] = encoded ? Encode(Decode(code) * static_cast<float>(alpha) / 255) : static_cast<unsigned>(std::lround(code * alpha / 255.0));
    }
    want[3] = alpha;
    return want;
}

// One frame of the layout: a window of a filled rect, and some type below it.
struct Look {
    int x = 8, y = 8;  // the corner of the rect, in the window
    ImU32 colour = IM_COL32(210, 130, 90, 128);
    bool window = true;  // false: nothing at all
    float size = 16;     // of the type
};

// A window with nothing of its own: no background, no border, no padding. What is drawn in it is all there is.
void Open(int x, int y, int wide, int high) {
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(x), static_cast<float>(y)));
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(wide), static_cast<float>(high)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);  // it would also take a pixel off the window's clip
    ImGui::Begin("panel", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
    ImGui::PopStyleVar(2);
}

void Frame(const Look& look) {
    ImGui::NewFrame();
    if (look.window) {
        Open(kLeft, kTop, kSide, kHigh);
        const auto corner = ImVec2(static_cast<float>(kLeft + look.x), static_cast<float>(kTop + look.y));
        ImGui::GetWindowDrawList()->AddRectFilled(corner, ImVec2(corner.x + kRectWide, corner.y + kRectHigh), look.colour);
        ImGui::SetCursorPos(ImVec2(8, kType + 4));
        ImGui::PushFont(nullptr, look.size);
        ImGui::TextUnformatted("Panel 0123");
        ImGui::PopFont();
        ImGui::End();
    }
    ImGui::Render();
}

// A layout the size of the image, in Barlow, that writes nothing to disk. It is the current context.
ImGuiContext* NewLayout() {
    ImGuiContext* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);  // a new context is current only when none was
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(kWidth, kHeight);
    io.DeltaTime = 1.0f / 60;
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;  // the bytes are the mod's own
    const auto bytes = render::PanelFontRegular();
    io.Fonts->AddFontFromMemoryTTF(const_cast<std::uint8_t*>(bytes.data()), static_cast<int>(bytes.size()), 16.0f, &config);
    return context;
}

// A layout with a picture drawn on its own device, torn down in the order that the picture asks for.
class Layout {
public:
    Layout(Gpu& gpu, render::GpuWork& work, DXGI_FORMAT format) : gpu_(gpu), work_(work), context_(NewLayout()) {
        std::string error;
        picture = render::PanelPicture::Create(gpu.device.Get(), gpu.queue.Get(), format, context_, error);
        Must(picture != nullptr, error.c_str());
    }
    ~Layout() {
        work_.Wait();
        picture.reset();
        ImGui::DestroyContext(context_);
    }
    Layout(const Layout&) = delete;
    Layout& operator=(const Layout&) = delete;

    ImGuiContext* context() const { return context_; }
    ComPtr<ID3D12Resource> Image(DXGI_FORMAT format, UINT width = kWidth, UINT height = kHeight) {
        return gpu_.Texture(format, width, height, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    }

    // Records what the layout last drew on the image and waits for the GPU. False with the picture's reason.
    bool Draw(ID3D12Resource* image, std::string& error) {
        bool recorded = false;
        Must(work_.Run([&](ID3D12GraphicsCommandList* list) { recorded = picture->Record(list, ImGui::GetDrawData(), image, error); }, error),
             "the list runs");
        work_.Wait();
        return recorded;
    }
    // The frame, drawn: the pixels the image holds.
    std::vector<Pixel> Show(const Look& look, ID3D12Resource* image) {
        std::string error;
        Frame(look);
        Must(Draw(image, error), error.c_str());
        return gpu_.Read(image, kTarget);
    }

    std::unique_ptr<render::PanelPicture> picture;

private:
    Gpu& gpu_;
    render::GpuWork& work_;
    ImGuiContext* context_;
};

struct Seen {
    unsigned off = 0;     // the most that any channel of the rect is from what it should hold
    unsigned stray = 0;   // pixels that are neither the rect nor the type's rows, and not exactly (0,0,0,0)
    unsigned type = 0;    // pixels of the type's rows that are not (0,0,0,0)
};

Seen Scan(const std::vector<Pixel>& pixels, const Look& look, bool encoded, bool blue_first) {
    Seen seen;
    const auto want = Expected(look.colour, encoded);
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const auto got = Channels(pixels[y * kWidth + x], blue_first);
            const int dx = static_cast<int>(x) - kLeft - look.x, dy = static_cast<int>(y) - kTop - look.y;
            const bool rect = look.window && dx >= 0 && dx < kRectWide && dy >= 0 && dy < kRectHigh;
            const bool type = look.window && static_cast<int>(x) >= kLeft && static_cast<int>(x) < kLeft + kSide &&
                              static_cast<int>(y) >= kTop + kType && static_cast<int>(y) < kTop + kHigh;
            if (rect) {
                for (int c = 0; c < 4; ++c) seen.off = std::max(seen.off, got[c] > want[c] ? got[c] - want[c] : want[c] - got[c]);
            } else if (got != Rgba{}) {
                (type ? seen.type : seen.stray) += 1;
            }
        }
    }
    return seen;
}

// What a frame of the layout must have drawn on the image: the rect, some type, and nothing anywhere else.
void Judge(const std::string& name, const std::vector<Pixel>& pixels, const Look& look, bool encoded, bool blue_first) {
    const auto seen = Scan(pixels, look, encoded, blue_first);
    std::printf("%s: the rect is off by %u at most, %u pixels of type, %u elsewhere\n", name.c_str(), seen.off, seen.type, seen.stray);
    Check(seen.stray == 0, (name + ": outside the window, and in it outside the rect and the type, exactly (0,0,0,0)").c_str());
    Check(seen.off <= 2, (name + ": the rect holds its colour times its alpha, premultiplied").c_str());
    Check(!look.window || seen.type > 20, (name + ": the type leaves pixels").c_str());
}

struct Case {
    const char* name;
    DXGI_FORMAT format, image;  // what the headset plans, and how its images are made
    bool blue_first;
};

// The colours and the alpha in every format, and a background that a second frame, and an empty one, leave clear.
void Formats(Gpu& gpu, render::GpuWork& work) {
    const Case cases[]{
        {"an sRGB image", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false},
        {"a UNORM image", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, false},
        {"an sRGB image of blue first", DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, true},
        {"an sRGB image made typeless", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_TYPELESS, false},
    };
    for (const auto& c : cases) {
        const bool encoded = Srgb(c.format);
        Layout layout(gpu, work, c.format);
        const auto image = layout.Image(c.image);
        const Look first, moved{.x = 60, .y = 16, .colour = IM_COL32(40, 200, 120, 255)}, empty{.window = false};
        Judge(std::string(c.name) + ", first frame", layout.Show(first, image.Get()), first, encoded, c.blue_first);
        Judge(std::string(c.name) + ", the rect moved", layout.Show(moved, image.Get()), moved, encoded, c.blue_first);
        Judge(std::string(c.name) + ", nothing laid out", layout.Show(empty, image.Get()), empty, encoded, c.blue_first);
    }
}

// Every grey of 256, drawn opaque, one pixel wide: how far the codes of an sRGB image come out from the codes given.
void Greys(Gpu& gpu, render::GpuWork& work) {
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM}) {
        Layout layout(gpu, work, format);
        const auto image = layout.Image(format);
        std::string error;
        ImGui::NewFrame();
        Open(0, 0, kWidth, 16);
        for (unsigned grey = 0; grey < 256; ++grey) {
            const auto x = static_cast<float>(grey);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, 0), ImVec2(x + 1, 16), IM_COL32(grey, grey, grey, 255));
        }
        ImGui::End();
        ImGui::Render();
        Must(layout.Draw(image.Get(), error), error.c_str());
        const auto pixels = gpu.Read(image.Get(), kTarget);
        unsigned worst = 0, worst_lit = 0;
        for (unsigned grey = 0; grey < 256; ++grey) {
            const auto got = Channels(pixels[8 * kWidth + grey], false);
            for (int c = 0; c < 3; ++c) {
                const unsigned off = got[c] > grey ? got[c] - grey : grey - got[c];
                worst = std::max(worst, off);
                if (grey >= 64) worst_lit = std::max(worst_lit, off);
            }
            Must(got[3] == 255, "opaque stays opaque");
        }
        const bool encoded = Srgb(format);
        std::printf("%s: a grey is off by %u at most, by %u from 64 up\n", encoded ? "an sRGB image" : "a UNORM image", worst, worst_lit);
        Check(encoded ? worst <= 7 && worst_lit <= 2 : worst <= 1, encoded ? "an sRGB image: only the darkest greys lose their steps" : "a UNORM image: the greys are the codes given");
    }
}

std::vector<ImU32> Colours(const ImDrawData* draw) {
    std::vector<ImU32> colours;
    for (const ImDrawList* list : draw->CmdLists) {
        for (const ImDrawVert& vertex : list->VtxBuffer) colours.push_back(vertex.col);
    }
    return colours;
}

// The layout's vertices are its own: after the picture they hold what they held, so the same frame can be drawn again.
void DrawDataStays(Gpu& gpu, render::GpuWork& work) {
    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    const auto one = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB), two = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    std::string error;
    Frame(Look{});
    const auto before = Colours(ImGui::GetDrawData());
    Must(!before.empty(), "the layout has vertices");
    Must(layout.Draw(one.Get(), error), error.c_str());
    Check(Colours(ImGui::GetDrawData()) == before, "the vertices hold the colours they held");
    Must(layout.Draw(two.Get(), error), error.c_str());
    Check(Colours(ImGui::GetDrawData()) == before && gpu.Read(one.Get(), kTarget) == gpu.Read(two.Get(), kTarget),
          "so the same frame drawn again on another image is the same");
}

// What is refused, and that a refusal leaves the image and the list as they were.
void Refusals(Gpu& gpu, render::GpuWork& work) {
    std::string error;
    const auto device = gpu.device.Get();
    ImGuiContext* bare = NewLayout();
    Check(!render::PanelPicture::Create(device, gpu.queue.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, bare, error) && !error.empty(),
          "an image of 16 bits is refused");
    error.clear();
    Check(!render::PanelPicture::Create(device, gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, error) && !error.empty(), "so is no layout");
    ImGui::DestroyContext(bare);

    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    error.clear();
    Check(!render::PanelPicture::Create(device, gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, layout.context(), error) && !error.empty(),
          "and a second renderer in a layout");

    const auto image = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    const auto good = layout.Show(Look{}, image.Get());
    // The refused image itself must come out as it went in: a refusal that drew first and then said no would show here.
    const auto refused = [&](const char* what, ID3D12Resource* on, D3D12_RESOURCE_STATES state) {
        const auto before = gpu.Read(on, state);
        error.clear();
        const bool no = !layout.Draw(on, error) && !error.empty();
        Check(no && gpu.Read(on, state) == before, what);
    };
    const auto plain = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    refused("an image that cannot be drawn into is refused", plain.Get(), D3D12_RESOURCE_STATE_COMMON);
    const auto other = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM);
    refused("so is an image of another format", other.Get(), kTarget);
    const auto narrow = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth / 2, kHeight);
    refused("so is an image of another size than the layout", narrow.Get(), kTarget);
    ImGui::GetIO().DisplaySize = ImVec2(kWidth / 2, kHeight);
    Frame(Look{});
    refused("and a layout of another size than the image", image.Get(), kTarget);
    ImGui::GetIO().DisplaySize = ImVec2(kWidth, kHeight);
    Check(gpu.Read(image.Get(), kTarget) == good, "the good image is still what it was");
}

// The renderer works in the layout's context whichever is current, and leaves current the one that was.
void Contexts(Gpu& gpu, render::GpuWork& work) {
    std::string error;
    ImGuiContext* layout = NewLayout();
    ImGuiContext* other = ImGui::CreateContext();
    ImGui::SetCurrentContext(other);  // the one that the picture must leave current
    auto picture = render::PanelPicture::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, layout, error);
    Must(picture != nullptr, error.c_str());
    Check(ImGui::GetCurrentContext() == other, "creating the picture leaves the current context as it was");
    ImGui::SetCurrentContext(layout);
    Frame(Look{});
    ImGui::SetCurrentContext(other);
    const auto image = gpu.Texture(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kWidth, kHeight, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, kTarget);
    bool recorded = false;
    Must(work.Run([&](ID3D12GraphicsCommandList* list) {
             ImGui::SetCurrentContext(layout);
             ImDrawData* draw = ImGui::GetDrawData();
             ImGui::SetCurrentContext(other);
             recorded = picture->Record(list, draw, image.Get(), error);
         }, error), "the list runs");
    work.Wait();
    Must(recorded, error.c_str());
    Check(ImGui::GetCurrentContext() == other, "drawing leaves it as it was");
    Judge("another context current", gpu.Read(image.Get(), kTarget), Look{}, true, false);
    picture.reset();
    Check(ImGui::GetCurrentContext() == other, "and so does taking the picture down");
    ImGui::DestroyContext(layout);
    ImGui::DestroyContext(other);
}

// A picture of one format taken down, and another of another format made on the same layout.
void Rebuilt(Gpu& gpu, render::GpuWork& work) {
    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    const Look look;
    Judge("first picture", layout.Show(look, layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB).Get()), look, true, false);
    layout.picture.reset();
    std::string error;
    layout.picture = render::PanelPicture::Create(gpu.device.Get(), gpu.queue.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, layout.context(), error);
    Must(layout.picture != nullptr, error.c_str());
    Judge("second picture, on the same layout", layout.Show(look, layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM).Get()), look, false, false);
}

// Type of a new size in every frame, until the font atlas has moved to a texture of its own and the old one is gone.
void Grows(Gpu& gpu, render::GpuWork& work) {
    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->TexMinWidth = 128;  // a small atlas to start, so that it is full early
    atlas->TexMinHeight = 64;
    const auto image = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    int first_texture = -1, moved_at = -1, frames = 0;
    for (; frames < 60 && (moved_at < 0 || frames < moved_at + 10); ++frames) {
        Look look;
        look.size = 14.0f + 2 * static_cast<float>(frames % 25);
        const auto pixels = layout.Show(look, image.Get());
        if (first_texture < 0) first_texture = atlas->TexData->UniqueID;
        if (moved_at < 0 && atlas->TexData->UniqueID != first_texture) moved_at = frames;
        Must(Scan(pixels, look, true, false).stray == 0 && Scan(pixels, look, true, false).off <= 2 && Scan(pixels, look, true, false).type > 20,
             "every frame of the type that grows is drawn");
    }
    std::printf("the atlas moved to a new texture at frame %d, %d frames in all\n", moved_at, frames);
    Check(moved_at >= 0, "the font atlas moved to a new texture on the way");
}

// A layout that was warmed is recorded without waiting for the GPU, behind a queue that does nothing for two seconds.
void Warmed(Gpu& gpu, render::GpuWork& work) {
    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    std::string error;
    Check(!layout.picture->Warm(nullptr, error) && !error.empty(), "nothing to warm is refused");
    const auto image = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    const Look look;
    Frame(look);
    Must(layout.picture->Warm(ImGui::GetDrawData(), error), error.c_str());

    ComPtr<ID3D12Fence> gate;
    Must(SUCCEEDED(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))), "a fence");
    gpu.queue->Wait(gate.Get(), 1);  // from here the GPU does nothing until the gate opens
    std::atomic<bool> opened = false;
    std::thread opener([&] {  // so that a picture that does wait ends the test, late, and not never
        for (int tenth = 0; tenth < 200 && !opened; ++tenth) Sleep(10);
        gate->Signal(1);
    });
    bool recorded = false;
    const auto start = std::chrono::steady_clock::now();
    const bool ran = work.Run([&](ID3D12GraphicsCommandList* list) { recorded = layout.picture->Record(list, ImGui::GetDrawData(), image.Get(), error); }, error);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    opened = true;
    opener.join();
    work.Wait();
    Must(ran && recorded, error.c_str());
    std::printf("the warmed layout was recorded in %lld ms, behind a queue held for two seconds\n", static_cast<long long>(took));
    Check(took < 1000, "recording a warmed layout does not wait for the queue");
    Judge("warmed", gpu.Read(image.Get(), kTarget), look, true, false);
}

// Six frames wait behind a queue that does nothing, each on an image of its own. Each must keep what it drew.
void Stalled(Gpu& gpu, render::GpuWork& work) {
    Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    std::string error;
    const auto warm = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    layout.Show(Look{}, warm.Get());  // the font atlas goes up now: with the queue held it could never finish

    ComPtr<ID3D12Fence> gate;
    Must(SUCCEEDED(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))), "a fence");
    gpu.queue->Wait(gate.Get(), 1);  // from here the GPU does nothing until the gate opens
    constexpr int kLists = 6;        // as many as GpuWork lets wait
    ComPtr<ID3D12Resource> images[kLists];
    Look looks[kLists];
    for (int i = 0; i < kLists; ++i) {
        images[i] = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
        looks[i].x = 6 + 14 * i;
        looks[i].y = 4 + 4 * i;
        Frame(looks[i]);
        bool recorded = false;
        Must(work.Run([&](ID3D12GraphicsCommandList* list) { recorded = layout.picture->Record(list, ImGui::GetDrawData(), images[i].Get(), error); }, error) && recorded,
             "six lists go in without waiting");
    }
    gate->Signal(1);
    work.Wait();
    for (int i = 0; i < kLists; ++i) Judge("a list that waited, number " + std::to_string(i), gpu.Read(images[i].Get(), kTarget), looks[i], true, false);
}

ULONG Refs(ID3D12Device* device) {
    device->AddRef();
    return device->Release();
}

// Everything that the picture made, it gives back.
void Released(Gpu& gpu, render::GpuWork& work) {
    work.Wait();
    const ULONG before = Refs(gpu.device.Get());
    {
        Layout layout(gpu, work, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
        const auto image = layout.Image(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
        layout.Show(Look{}, image.Get());
        layout.Show(Look{.x = 60}, image.Get());
    }
    gpu.Wait();
    const ULONG after = Refs(gpu.device.Get());
    std::printf("the device has %lu references before the picture and %lu after it\n", before, after);
    Check(after == before, "the picture, its renderer and the font atlas leave nothing on the device");
}

}  // namespace

int main() {
    Gpu gpu;
    std::string error;
    auto work = render::GpuWork::Create(gpu.device.Get(), gpu.queue.Get(), error);
    Must(work != nullptr, error.c_str());

    Formats(gpu, *work);
    Greys(gpu, *work);
    DrawDataStays(gpu, *work);
    Refusals(gpu, *work);
    Contexts(gpu, *work);
    Rebuilt(gpu, *work);
    Grows(gpu, *work);
    Warmed(gpu, *work);
    Stalled(gpu, *work);
    Released(gpu, *work);
}
