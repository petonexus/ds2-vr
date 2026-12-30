// How the laser, the trigger, A, B and the stick play on the panel, and the measures of its pages. Dear ImGui does the rest on
// the CPU and leaves draw data for the GPU. panel_look.inl draws what makes it look like the game's own menus,
// panel_pages.inl lays out the three tabs, and panel_compare.inl the forms of the picture and the strip that changes them.
// Every size and space is a name below, so the look changes in one place.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "render/panel_ui.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <charconv>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <numbers>
#include <utility>

#include "core/control_art.h"
#include "core/control_map.h"
#include "core/fps_meter.h"
#include "core/gesture_art.h"
#include "core/preview_mark.h"
#include "core/tips.h"
#include "core/wrist.h"
#include "render/panel_fonts.h"

namespace render {
namespace {

// Colours: near-black glass with a slight blue, thin cyan lines, light grey-white type and a dimmer grey.
constexpr ImU32 kGlass = IM_COL32(8, 14, 22, 250);  // of the small guides: a brighter share of the day would wash out their type
constexpr ImU32 kCyan = IM_COL32(0x5a, 0xd2, 0xf0, 255);
constexpr ImU32 kOrange = IM_COL32(0xe8, 0x78, 0x1c, 255);  // the game's own for what went wrong, a little brighter
constexpr ImU32 kCyanLine = IM_COL32(0x5a, 0xd2, 0xf0, 150);     // outlines of buttons and of the panel
constexpr ImU32 kCyanFaint = IM_COL32(0x5a, 0xd2, 0xf0, 50);     // rules between rows
constexpr ImU32 kText = IM_COL32(0xe8, 0xf0, 0xf4, 255);
constexpr ImU32 kTextDim = IM_COL32(0x8e, 0xa4, 0xae, 255);
constexpr ImU32 kTextOff = IM_COL32(0x8e, 0xa4, 0xae, 90);  // on a button that does nothing now
constexpr ImU32 kLineOff = IM_COL32(0x8e, 0xa4, 0xae, 60);
constexpr ImU32 kTextOnCyan = IM_COL32(6, 20, 28, 255);  // on a chosen button
constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 150);        // under the pointer, so it shows over cyan too

// Type. Each font is used at its own size only: without a renderer the atlas holds just those.
constexpr float kRegularSize = 34, kMediumSize = 38, kLightSize = 28;
constexpr float kLetterSpace = 3;  // between the letters of a tab name or a section head

// Space, in pixels of the picture.
constexpr float kWidth = static_cast<float>(kPanelWidth), kHeight = static_cast<float>(kPanelHeight);
constexpr float kMargin = 40;         // between the edge of the panel and what it holds
constexpr float kHeaderHeight = 118;  // the title, the tabs and the close button
constexpr float kFooterHeight = 60;   // what each button does
constexpr float kContentGap = 14;     // between the header and the page
constexpr float kInset = 14;          // in a row, before its text and after its buttons
constexpr float kLine = 2;            // the edge of the panel and of every button
constexpr float kRule = 1;            // between rows
constexpr float kKickerSize = 22, kKickerY = 16;  // the small line over the title
constexpr float kTitleX = 56, kTitleY = 48, kTitleSize = 52;
constexpr float kTabTop = 44, kTabHeight = 60, kTabPad = 18;
constexpr float kPlateHeight = 34, kPlateSize = 24;  // the name of a button on its plate
constexpr float kScrollbar = 16;
constexpr float kButtonHeight = 72, kCloseSize = 64, kStepWidth = 88, kValueWidth = 212, kGaugeWidth = 172;
constexpr float kOkWidth = 120, kNotOkWidth = 190, kVerdictHeight = 64, kButtonGap = 16;
constexpr float kSign = 14, kSignLine = 3;  // half the length of a -, + or x, and its thickness
constexpr float kRailWidth = 252, kRailGap = 36, kGroupHeight = 80, kGroupLow = 66, kGroupGap = 8, kRecenterHeight = 72;
constexpr float kSettingRow = 116;                // five of them fill the page, and a hint may take two lines
constexpr float kTitleLine = 44, kTitlePad = 14;  // a line of the title of a list, and the space above and below it all
constexpr float kCheckRowMin = 88, kCheckPad = 20, kNumberWidth = 44;
constexpr float kCheckArt = 104, kCheckArtGap = 7, kCheckLine = 10, kCheckSign = 40;  // the drawings of a check, and the lines under its text
constexpr float kControlName = 300, kControlRowMin = 72, kControlPad = 16, kControlArt = 80, kControlArtGap = 10;
constexpr float kCalmTop = 24;
constexpr float kStripTop = 666;  // the strip is the last sixth of the picture
constexpr float kStripSide = 24, kStripWords = 9, kStripFacts = 470, kStripButtons = 56, kStripButton = 62;
constexpr float kAppears = 0.16f;  // seconds in which the panel unfolds when it is opened

// The pointer: a ring with a dot. The ring closes in while the trigger or A is down.
constexpr float kRingRadius = 14, kRingPressed = 10, kRingLine = 3, kDotRadius = 4, kShadowLine = 3;

// The stick. It walks the focus like the arrows of a D-pad: out of the dead zone to start, back into it to stop, and slowly
// when held. A tab with nothing to focus is scrolled by the stick instead.
constexpr float kStickOn = 0.6f, kStickOff = 0.35f;
constexpr float kRepeatDelay = 0.45f, kRepeatRate = 0.3f;  // seconds, as the player feels them
constexpr float kNavDelayScale = 0.72f, kNavRateScale = 0.80f;  // ImGui shortens both for moves of the focus
constexpr float kScrollSpeed = 800;                        // pixels a second at the stick's end

enum class Glyph { Text, Minus, Plus, Cross };

// The panel's context while it is used. The caller's current one comes back afterwards: the panel never touches another.
class Current {
public:
    explicit Current(ImGuiContext* context) : before_(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(context); }
    ~Current() { ImGui::SetCurrentContext(before_); }
    Current(const Current&) = delete;
    Current& operator=(const Current&) = delete;

private:
    ImGuiContext* before_;
};

ImFont* AddFont(ImGuiIO& io, std::span<const std::uint8_t> bytes, float size, const char* name) {
    static constexpr ImWchar ranges[]{0x0020, 0x00FF, 0x2013, 0x2014, 0};
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;  // the bytes are built into the mod and last as long as it does
    std::snprintf(config.Name, sizeof config.Name, "%s", name);
    return io.Fonts->AddFontFromMemoryTTF(const_cast<std::uint8_t*>(bytes.data()), static_cast<int>(bytes.size()), size, &config, ranges);
}

std::size_t Utf8Bytes(unsigned char first) { return first < 0xC0 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4; }

std::string Upper(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}

ImVec2 Measure(ImFont* font, float size, std::string_view text, float wrap = 0) {
    if (text.empty()) return ImVec2(0, 0);
    return font->CalcTextSizeA(size, FLT_MAX, wrap, text.data(), text.data() + text.size());
}

void Put(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 color, std::string_view text, float wrap = 0) {
    if (!text.empty()) list->AddText(font, size, at, color, text.data(), text.data() + text.size(), wrap);
}

// Small uppercase labels are set one letter at a time with air between them, as the game does. Returns the width; with no
// list it only measures.
float Spaced(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 color, std::string_view text) {
    float x = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::string_view letter = text.substr(i, Utf8Bytes(static_cast<unsigned char>(text[i])));
        if (list) Put(list, font, size, ImVec2(at.x + x, at.y), color, letter);
        x += Measure(font, size, letter).x + kLetterSpace;
        i += letter.size();
    }
    return std::max(x - kLetterSpace, 0.0f);
}

// The text, or its start ended with dots when it is wider than `width`; `wide` measures a string.
template <class Width>
std::string Fit(std::string_view text, float width, Width&& wide) {
    if (wide(text) <= width) return std::string(text);
    for (std::size_t end = text.size(); end > 0;) {
        do {
            --end;  // back one whole letter
        } while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80);
        std::size_t last = end;
        while (last > 0 && text[last - 1] == ' ') --last;
        const std::string cut = std::string(text.substr(0, last)) + "...";
        if (wide(cut) <= width) return cut;
    }
    return "...";
}

std::string FitPlain(ImFont* font, float size, std::string_view text, float width) {
    return Fit(text, width, [&](std::string_view s) { return Measure(font, size, s).x; });
}

// A section head broken into lines at its spaces, none wider than `width` once set with Spaced(). A word too long for a line
// is ended with dots.
std::vector<std::string> Lines(ImFont* font, float size, std::string_view text, float width) {
    const auto wide = [&](std::string_view s) { return Spaced(nullptr, font, size, ImVec2(0, 0), 0, s); };
    std::vector<std::string> lines;
    std::string line;
    for (std::size_t from = 0; from < text.size();) {
        std::size_t space = text.find(' ', from);
        if (space == std::string_view::npos) space = text.size();
        const std::string word = Fit(text.substr(from, space - from), width, wide);
        from = space + 1;
        if (word.empty()) continue;
        if (!line.empty() && wide(line + ' ' + word) > width) {
            lines.push_back(line);
            line.clear();
        }
        line += line.empty() ? word : ' ' + word;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// A button that was down when the panel opened counts as up until it is let go.
bool Held(bool down, bool& forgotten) {
    if (!down) forgotten = false;
    return down && !forgotten;
}

#include "render/panel_look.inl"
#include "render/panel_art.inl"
#include "render/wrist_vitals.inl"

// A button held down, and whether the laser was on the panel when it went down: a press counts from where it began.
struct Press {
    bool down = false, aimed = false;
    void Update(bool now, bool on_panel) {
        if (now && !down) aimed = on_panel;
        down = now;
    }
};

void Rule(ImDrawList* list, ImVec2 at, float width, float y, ImU32 color) {
    list->AddLine(ImVec2(at.x, y - kRule / 2), ImVec2(at.x + width, y - kRule / 2), color, kRule);
}

// The stick as one of the four arrows of a D-pad: -1 for none, else 0 up, 1 down, 2 left, 3 right. The way in is longer
// than the way out, so a stick resting near the edge of the dead zone does not flutter.
int Arrow(float x, float y, int held) {
    const float push[4] = {y, -y, -x, x};
    const int best = static_cast<int>(std::max_element(push, push + 4) - push);
    return push[best] > (best == held ? kStickOff : kStickOn) ? best : -1;
}

}  // namespace

struct PanelUi::State {
    struct Hit {
        bool pressed = false, lit = false, held = false;
    };

    ImGuiContext* context = nullptr;
    ImFont* regular = nullptr;
    ImFont* medium = nullptr;
    ImFont* light = nullptr;
    ImDrawData* draw_data = nullptr;
    core::UiLanguage language = core::UiLanguage::English;
    core::ControlMap controls{};
    using Slot = core::ControlSlot;
    const char* Cap(Slot key) const { return core::ControlLabel(controls, key, language, true); }
    const char* Name(Slot key) const { return core::ControlLabel(controls, key, language); }
    enum class StaticView { None, Guide, Bar, Sight, Wheel, Reader, Ride, Goal, Zipline, Monitor, Orders, Project, Mark, Ammo, Edge, Scope, Lean, CargoLabel, CargoList, Prompts, Touch, Dark, Count, Tip, Like, Case, Compass, Fps, LadderDot, Observer };
    bool goal_fits = false, tip_fits = false;
    WristDetailCopy wrist_detail_copy{};
    const char* T(const char* en, const char* pt) const { return core::UiText(language, en, pt); }
    struct Layout {
        StaticView view;
        unsigned number = 0;
        bool content = false, extend = false;
        core::GearList gear{};
        bool waiting = false;
        bool unstable = false;
        core::Vitals levels{};
        core::RideGauge ride{};
        std::array<char, 384> goal{};
        core::WristCargo cargo{};
        core::SuitBattery suit{};
        core::AmmoCount ammo{};
        core::CaseLeft worn{};
        bool shortcuts = false;
        std::optional<std::array<float, 2>> ray{};  // where the right hand points at the wheel
        std::optional<core::CargoGoal> piece_goal{};  // of the label
        core::CargoPage pieces{};  // of the label only the first
        core::CargoNote note{};
        core::PromptCard prompts{};
        core::GoalArrow way{};
        core::scope::Marks marked{};
        core::FpsReading fps{};
        core::WheelCue wheel_cue = core::WheelCue::Hidden;
        bool operator==(const Layout&) const = default;
    };
    Layout last{StaticView::None};
    ImGuiBackendFlags backend = 0;
    // World pose is submitted separately. Reuse the CPU geometry until a visible input
    // changes. Give the renderer a fresh frame for pending font uploads or a new backend.
    bool Matches(const Layout& layout, const ImGuiIO& io) const {
        if (!draw_data || !draw_data->Valid || last != layout || backend != io.BackendFlags) return false;
        if (backend & ImGuiBackendFlags_RendererHasTextures) {
            if (draw_data->Textures)
                for (const auto* t : *draw_data->Textures)
                    if (t->Status != ImTextureStatus_OK) return false;
        } else if (!io.Fonts->TexIsBuilt) return false;
        return true;
    }
    // Compare what goes to the GPU, including the pointer and scissor changes. Plane motion, input
    // and time can change without changing the pixels. Keep one allocation at the largest layout.
    std::vector<std::byte> previous;
    std::uint64_t picture = 0, page_picture = 0;
    bool ended_with_pointer = false;

    void Remember(const ImDrawData& data, bool atlas, const ImDrawList* cursor = nullptr) {
        std::size_t at = 0;
        bool changed = !picture;
        const bool last_cursor = cursor && data.CmdLists.Size && data.CmdLists.back() == cursor;
        bool only_pointer = false;
        const auto compare = [&](const auto& value, std::size_t count = 1) {
            const auto bytes = count * sizeof(value);
            if (at + bytes > previous.size()) {
                previous.resize(at + bytes);
                changed = true;
            }
            if (changed || std::memcmp(previous.data() + at, &value, bytes) != 0) {
                std::memcpy(previous.data() + at, &value, bytes);
                changed = true;
            }
            at += bytes;
        };
        if (atlas && data.Textures) {
            for (const auto* texture : *data.Textures) changed |= texture->Status != ImTextureStatus_OK;
        }
        compare(data.DisplayPos);
        compare(data.DisplaySize);
        compare(data.FramebufferScale);
        compare(data.CmdLists.Size);
        const auto buffer = [&](const auto& items) {
            compare(items.Size);
            if (items.Size) compare(items.Data[0], items.Size);
        };
        for (const auto* list : data.CmdLists) {
            for (const auto& cmd : list->CmdBuffer) changed |= cmd.UserCallback != nullptr;
            buffer(list->CmdBuffer);
            buffer(list->IdxBuffer);
            // Pointer() owns the foreground list. Ignore only its vertices for the page number,
            // after comparing the entire underlying page, including focus, clips and hover changes.
            const auto& vertices = list->VtxBuffer;
            compare(vertices.Size);
            if (last_cursor && list == cursor && ended_with_pointer && !changed) only_pointer = true;
            if (vertices.Size) compare(vertices.Data[0], vertices.Size);
        }
        if (changed || at != previous.size()) {
            ++picture;
            if (!only_pointer || at != previous.size()) page_picture = picture;
        }
        ended_with_pointer = last_cursor;
        previous.resize(at);
    }
    PanelTab tab = PanelTab::Settings;
    bool fresh = true;         // a tab was just shown: its list starts at the top, with the focus on its first item
    bool focus_first = false;  // for the rest of this frame
    bool from_top = false;     // another group of settings: its list starts at the top, and the focus stays where it is
    std::size_t group = 0;     // of the settings, kept until the mod ends
    float scroll = 0;          // how far down the list is, or has to go back to
    int settles = 0;           // frames in which it goes back there: ImGui learns how long a list is by drawing it once
    bool settling = false;     // for the rest of this frame
    std::size_t focused_check = 0;
    std::size_t focused_row = 0;  // one past the row that holds the focus of the stick, in the last frame
    float appeared = kAppears;    // how long the panel has been open, up to the time it takes to unfold
    std::size_t selected_rehearsal = 0;
    bool choosing_rehearsal = false;
    bool back_down = false, accept_down = false;
    bool stick_spent = false;  // this push of the stick has changed what the strip changes
    int arrow = -1;
    std::optional<ImVec2> pointer;
    float stick_y = 0, seconds = 0;
    struct VisibleRect { std::array<float, 4> bounds; bool full; };
    std::map<std::string, VisibleRect, std::less<>> rects;
    std::string hovered;
    std::vector<PanelAction> actions;
    Press trigger_press, a_press;
    // What is down when the panel opens (or is made) is not a press until it is let go: set again by Show().
    bool ignore_click = true, ignore_accept = true, ignore_back = true, ignore_stick = true;
    bool in_list = false;  // while the list is drawn: only its items take the stick and A

    State() {
        const Current keep(nullptr);  // CreateContext makes its own the current one; this gives the caller's back
        context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        io.KeyRepeatDelay = kRepeatDelay / kNavDelayScale;
        io.KeyRepeatRate = kRepeatRate / kNavRateScale;
        ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
        platform.Platform_GetClipboardTextFn = nullptr;
        platform.Platform_SetClipboardTextFn = nullptr;
        platform.Platform_SetImeDataFn = nullptr;
        platform.Platform_OpenInShellFn = nullptr;
        regular = AddFont(io, PanelFontRegular(), kRegularSize, "Barlow Condensed Regular");
        medium = AddFont(io, PanelFontMedium(), kMediumSize, "Barlow Condensed Medium");
        light = AddFont(io, PanelFontLight(), kLightSize, "Barlow Condensed Light");

        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowPadding = style.ItemSpacing = ImVec2(0, 0);
        style.WindowRounding = style.ChildRounding = style.FrameRounding = style.ScrollbarRounding = 0;
        style.WindowBorderSize = style.ChildBorderSize = 0;
        style.ScrollbarSize = kScrollbar;
        style.Colors[ImGuiCol_ScrollbarBg] = ImGui::ColorConvertU32ToFloat4(kCyanFaint);
        style.Colors[ImGuiCol_ScrollbarGrab] = ImGui::ColorConvertU32ToFloat4(kCyanLine);
        style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImGui::ColorConvertU32ToFloat4(kCyan);
        style.Colors[ImGuiCol_ScrollbarGrabActive] = ImGui::ColorConvertU32ToFloat4(kCyan);
        style.Colors[ImGuiCol_NavCursor] = ImGui::ColorConvertU32ToFloat4(kCyan);  // the ring around the focused item
    }

    ~State() { ImGui::DestroyContext(context); }
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    // Show() and a new panel: what is down is no press until it is let go and pressed again.
    void Forget() { ignore_click = ignore_accept = ignore_back = ignore_stick = true; }

    // From left to right. A player with the guide and no list for this run has no use for the tab of the run.
    std::vector<PanelTab> Tabs(const PanelView& view) const {
        std::vector<PanelTab> tabs;
        if (!view.guide.empty()) tabs.push_back(PanelTab::Guide);
        tabs.push_back(PanelTab::Settings);
        if (view.run) tabs.push_back(PanelTab::Run);
        tabs.push_back(PanelTab::Controls);
        return tabs;
    }

    // Whether the focus has anything to walk to on the tab shown.
    bool Focusable(const PanelView& view) const {
        return tab == PanelTab::Settings ? !view.settings.empty() :
               tab == PanelTab::Run && (!view.checks.empty() || !view.rehearsals.empty());
    }

    std::vector<PanelAction> Frame(const PanelInput& raw, const PanelView& view) {
        const Current current(context);
        last.view = StaticView::None;
        rects.clear();
        hovered.clear();
        actions.clear();
        if (std::exchange(selected_rehearsal, view.selected_rehearsal) != view.selected_rehearsal) fresh = true;
        const bool strip = OnStrip(view);
        if (raw.tab_step != 0 && !strip) {
            const auto tabs = Tabs(view);
            const auto at = static_cast<std::size_t>(std::ranges::find(tabs, tab) - tabs.begin());
            Select(tabs[(at + (raw.tab_step > 0 ? 1 : tabs.size() - 1)) % tabs.size()]);
        }
        PanelInput input = raw;
        input.click = Held(raw.click, ignore_click);
        input.accept = Held(raw.accept, ignore_accept);
        input.back = Held(raw.back, ignore_back);
        if (!Held(std::abs(raw.stick_x) > kStickOff || std::abs(raw.stick_y) > kStickOff, ignore_stick)) input.stick_x = input.stick_y = 0;
        if (input.back && !back_down) actions.push_back({strip ? PanelAction::Kind::Whole : PanelAction::Kind::Close, 0, 0});
        back_down = input.back;
        if (strip) PlayStrip(input, view);

        ImGuiIO& io = ImGui::GetIO();
        Feed(io, input, !strip && Focusable(view));
        if (!(io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) && !io.Fonts->TexIsBuilt)
            ImFontAtlasBuildMain(io.Fonts);  // with no renderer to do it, the atlas is built here, as an old backend would
        ImGui::NewFrame();
        if (pointer) ImGui::SetNavCursorVisible(false);  // the laser is on the panel: it, not the focus, shows what is aimed at
        Draw(view);
        const auto* cursor = pointer ? ImGui::GetForegroundDrawList() : nullptr;
        ImGui::Render();
        draw_data = ImGui::GetDrawData();
        if (draw_data && appeared < kAppears && !strip) {
            appeared += io.DeltaTime;
            Unfold(*draw_data, std::min(appeared / kAppears, 1.0f));
        }
        if (draw_data) Remember(*draw_data, (io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) != 0, cursor);
        return std::move(actions);
    }

    // The panel opens from a line across its middle, as the game's holograms do, and is whole at a `part` of 1.
    static void Unfold(ImDrawData& data, float part) {
        const float open = 1 - (1 - part) * (1 - part) * (1 - part), middle = kHeight / 2;
        const auto place = [&](float& y) { y = middle + (y - middle) * open; };
        for (auto* list : data.CmdLists) {
            for (auto& v : list->VtxBuffer) {
                place(v.pos.y);
                v.col = Faint(v.col, static_cast<unsigned>(static_cast<float>(v.col >> IM_COL32_A_SHIFT) * open));
            }
            for (auto& cmd : list->CmdBuffer) {
                place(cmd.ClipRect.y);
                place(cmd.ClipRect.w);
            }
        }
    }

    template<class Paint>
    void Passive(Paint paint, const Layout& layout, ImVec2 canvas = {kWidth, kHeight}) {
        const Current current(context);
        ImGuiIO& io = ImGui::GetIO();
        if (Matches(layout, io) && draw_data->DisplaySize.x == canvas.x && draw_data->DisplaySize.y == canvas.y) return;
        last = layout;
        backend = io.BackendFlags;
        io.DisplaySize = canvas;
        io.DeltaTime = 1.0f / 90;
        if (!(io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) && !io.Fonts->TexIsBuilt)
            ImFontAtlasBuildMain(io.Fonts);
        ImGui::NewFrame();
        paint(ImGui::GetBackgroundDrawList());
        ImGui::Render();
        draw_data = ImGui::GetDrawData();
        if (draw_data) Remember(*draw_data, (io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) != 0);
    }

    void Guide(ImDrawList* list, bool full, bool unstable, core::Vitals levels) {
        const float width = static_cast<float>(kGuideWidth);
        const float height = static_cast<float>(full ? kGuideHeight : kGuideBar);
        list->AddRectFilled({2, 2}, {width - 2, height - 2}, kGlass);
        list->AddRectFilled({2, 2}, {7, height - 2}, kCyan);
        if (!unstable && levels.Visible()) DrawVitals(list, regular, levels, language);
        else {
            list->AddText(medium, kMediumSize, {32, 22}, unstable ? kOrange : kText,
                          unstable ? T("BALANCE UNSTABLE", "EQUILÍBRIO INSTÁVEL") : T("MAP & ORDERS", "MAPA E PEDIDOS"));
            list->AddText(regular, kRegularSize, {444, 24}, kText, unstable ? T("Map", "Mapa") : T("Tap", "Toque"));
        }
        WatchMenu(list, medium, unstable || !levels.Visible() ? nullptr : regular, levels.condition, language);
        if (full) {
            Rule(list, {30, 0}, width - 58, 83, kCyanFaint);
            const bool swapped = controls.sources[11] == 12;
            list->AddText(regular, kRegularSize, {32, 92}, kText, swapped ? T("On map, push right stick left for wheel", "No mapa, analógico direito à esquerda") :
                                                                           T("On map, push left stick left for wheel", "No mapa, analógico esquerdo à esquerda"));
            list->AddText(regular, kRegularSize, {32, 129}, kText, swapped ? T("On foot, push left stick up for gear", "A pé, analógico esquerdo para cima") :
                                                                            T("On foot, push right stick up for gear", "A pé, analógico direito para cima"));
        }
    }

    void Select(PanelTab to) {
        if (to == tab) return;
        tab = to;
        choosing_rehearsal = false;
        fresh = true;
        settles = 0;
    }

    void Feed(ImGuiIO& io, const PanelInput& input, bool focusable) {
        io.DisplaySize = ImVec2(kWidth, kHeight);
        io.DeltaTime = std::max(input.seconds, 1e-4f);
        pointer.reset();
        if (input.pointer) {
            const ImVec2 at((*input.pointer)[0], (*input.pointer)[1]);
            if (at.x >= 0 && at.x < kWidth && at.y >= 0 && at.y < kHeight) pointer = at;
        }
        if (pointer)
            io.AddMousePosEvent(pointer->x, pointer->y);
        else
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);  // the mouse is off the panel
        // A press counts from where it began: a trigger pulled off the panel is never a click. With the laser on the panel A
        // is a click too, on what is aimed at; with none it is the gamepad's A, on the focused item.
        trigger_press.Update(input.click, pointer.has_value());
        a_press.Update(input.accept, pointer.has_value());
        io.AddMouseButtonEvent(0, (trigger_press.down && trigger_press.aimed) || (a_press.down && a_press.aimed));
        io.AddKeyEvent(ImGuiKey_GamepadFaceDown, a_press.down && !a_press.aimed);
        arrow = focusable ? Arrow(input.stick_x, input.stick_y, arrow) : -1;
        constexpr ImGuiKey kArrows[] = {ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight};
        for (int i = 0; i < 4; ++i) io.AddKeyEvent(kArrows[i], i == arrow);
        stick_y = input.stick_y;
        seconds = io.DeltaTime;
    }

#include "render/panel_pages.inl"
#include "render/panel_compare.inl"

    // The part of an item that can be seen, for Rect().
    void Record(const std::string& name, ImVec2 lo, ImVec2 hi) {
        const ImDrawList* list = ImGui::GetWindowDrawList();
        const auto size = hi - lo;
        lo = ImMax(lo, list->GetClipRectMin());
        hi = ImMin(hi, list->GetClipRectMax());
        if (hi.x > lo.x && hi.y > lo.y) {
            const auto visible = hi - lo;
            rects[name] = {{lo.x, lo.y, visible.x, visible.y}, size.x - visible.x <= 1 && size.y - visible.y <= 1};
        }
    }

    // Something to point at. Its name is its id in ImGui, and the name that Rect() and hovered() give.
    Hit Item(const std::string& name, ImVec2 at, ImVec2 size, bool enabled = true) {
        ImGui::SetCursorScreenPos(at);
        ImGui::BeginDisabled(!enabled);
        Hit hit;
        // Without EnableNav the stick and A pass the item by: so they do for the tabs and the close button, which a grip, B or a
        // click works instead.
        hit.pressed = ImGui::InvisibleButton(name.c_str(), size, in_list ? ImGuiButtonFlags_EnableNav : ImGuiButtonFlags_None);
        ImGui::EndDisabled();
        Record(name, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        constexpr ImGuiHoveredFlags kUnderPointer = ImGuiHoveredFlags_NoNavOverride | ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
        if (ImGui::IsItemHovered(kUnderPointer)) hovered = name;
        hit.lit = enabled && ImGui::IsItemHovered();  // the pointer's, or the focus's when the stick is in use
        hit.held = enabled && ImGui::IsItemActive();
        if (focus_first && enabled && (!settling || ImGui::GetCurrentWindow()->ClipRect.Contains({ImGui::GetItemRectMin(), ImGui::GetItemRectMax()}))) {
            const bool shown = ImGui::GetIO().NavVisible && !pointer;  // putting the focus here must not hide or show its mark
            ImGui::SetItemDefaultFocus();  // the first frame: else ImGui's own pick, the first tab, takes the focus back
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            ImGui::SetNavCursorVisible(shown);
            focus_first = false;
        }
        return hit;
    }

    // A thin outlined box. It is lit under the pointer or the focus, and solid when chosen: in `chosen_in`, cyan unless it says
    // what went wrong.
    bool Button(const std::string& name, ImVec2 at, ImVec2 size, Glyph glyph, std::string_view label, bool chosen = false, bool enabled = true,
                ImU32 chosen_in = kCyan) {
        const Hit hit = Item(name, at, size, enabled);
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 end = at + size;
        ImU32 line = kCyanLine, ink = kText;
        if (!enabled) {
            line = kLineOff;
            ink = kTextOff;
        } else if (chosen) {
            list->AddRectFilled(at, end, chosen_in);
            line = chosen_in;
            ink = kTextOnCyan;
        } else {
            list->AddRectFilled(at, end, kDeep);  // on a lit row a button stays a button
            if (hit.lit || hit.held) {
                Lit(list, at, end, hit.held);
                line = kCyan;
            }
        }
        list->AddRect(at + ImVec2(kLine / 2, kLine / 2), end - ImVec2(kLine / 2, kLine / 2), line, 0.0f, kLine);
        const ImVec2 mid = at + size * 0.5f;
        const ImVec2 across(kSign, 0), down(0, kSign), slant(kSign * 0.7f, kSign * 0.7f), other(kSign * 0.7f, -kSign * 0.7f);
        switch (glyph) {
        case Glyph::Minus:
            list->AddLine(mid - across, mid + across, ink, kSignLine);
            break;
        case Glyph::Plus:
            list->AddLine(mid - across, mid + across, ink, kSignLine);
            list->AddLine(mid - down, mid + down, ink, kSignLine);
            break;
        case Glyph::Cross:
            list->AddLine(mid - slant, mid + slant, ink, kSignLine);
            list->AddLine(mid - other, mid + other, ink, kSignLine);
            break;
        case Glyph::Text:
            Spaced(list, regular, kRegularSize, mid - ImVec2(Spaced(nullptr, regular, kRegularSize, mid, ink, label) / 2, kRegularSize / 2), ink, label);
            break;
        }
        return hit.pressed && enabled;
    }

    // Where the laser meets the panel, above everything: a cyan ring with a dot.
    void Pointer() {
        if (!pointer) return;
        ImDrawList* list = ImGui::GetForegroundDrawList();
        const float radius = trigger_press.down || a_press.down ? kRingPressed : kRingRadius;
        list->AddCircle(*pointer, radius, kShadow, 0, kRingLine + kShadowLine);
        list->AddCircle(*pointer, radius, kCyan, 0, kRingLine);
        list->AddCircleFilled(*pointer, kDotRadius, kCyan);
    }
};

PanelUi::PanelUi() : state_(std::make_unique<State>()) {}
PanelUi::~PanelUi() = default;

void PanelUi::SetLanguage(core::UiLanguage language) {
    if (state_->language == language) return;
    state_->language = language;
    state_->last.view = State::StaticView::None;
}

void PanelUi::SetControls(const core::ControlMap& controls) {
    if (state_->controls == controls) return;
    state_->controls = controls;
    state_->last.view = State::StaticView::None;
}

std::vector<PanelAction> PanelUi::Frame(const PanelInput& input, const PanelView& view) { return state_->Frame(input, view); }

void PanelUi::WristGuide(bool full, bool unstable, core::Vitals levels) {
    state_->Passive([&](ImDrawList* list) { state_->Guide(list, full, unstable, levels); },
                    {full ? State::StaticView::Guide : State::StaticView::Bar, 0, false, false, {}, false, unstable, levels});
}

#include "render/panel_guides.inl"

void PanelUi::Appear() { state_->appeared = 0; }

void PanelUi::Show(PanelTab tab) {
    state_->last.view = State::StaticView::None;
    state_->tab = tab;
    state_->choosing_rehearsal = false;
    state_->fresh = true;
    state_->settles = 0;
    state_->Forget();
}

void PanelUi::Show(const PanelPlace& place) {
    Show(place.tab);
    state_->group = place.group;
    state_->choosing_rehearsal = place.rehearsals;
    state_->scroll = place.scroll;
    state_->fresh = false;
    state_->settles = 2;
}

PanelPlace PanelUi::Place() const { return {state_->tab, state_->group, state_->choosing_rehearsal, state_->scroll}; }

PanelTab PanelUi::tab() const { return state_->tab; }
core::UiLanguage PanelUi::language() const { return state_->language; }
ImGuiContext* PanelUi::context() const { return state_->context; }
ImDrawData* PanelUi::draw_data() const { return state_->draw_data; }
std::uint64_t PanelUi::picture() const { return state_->draw_data ? state_->picture : 0; }
std::uint64_t PanelUi::page_picture() const { return state_->draw_data ? state_->page_picture : 0; }

std::optional<std::array<float, 4>> PanelUi::Rect(std::string_view name) const {
    const auto found = state_->rects.find(name);
    if (found == state_->rects.end()) return std::nullopt;
    return found->second.bounds;
}

bool PanelUi::FullyVisible(std::string_view name) const {
    const auto found = state_->rects.find(name);
    return found != state_->rects.end() && found->second.full;
}

#include "render/wrist_goal.inl"
#include "render/wrist_monitor.inl"
#include "render/wrist_touch.inl"
#include "render/cargo_cards.inl"
#include "render/prompt_card.inl"

std::string PanelUi::hovered() const { return state_->hovered; }

}  // namespace render
