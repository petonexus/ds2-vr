// The agreement between the host, which stays in the game (src/loader), and the mod, which can be swapped while the game
// runs. Only plain data and plain functions cross it, because the two may come from different builds. A change in this
// file is a change of contract: a mod built with another one is refused, and the game has to be opened again.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

struct ID3D12CommandQueue;
struct ID3D12Device;
struct ID3D12Resource;

namespace live {

// A picture the game is about to show. The buffer is ready to be shown and must be left so, and it is only the mod's
// until the call returns. Work on it goes to `queue`, the one that shows it.
struct Presented {
    ID3D12Device* device;
    ID3D12CommandQueue* queue;
    ID3D12Resource* buffer;
    std::uint64_t id;             // counts up
    std::int64_t qpc;
    std::uint32_t color_space;    // a DXGI_COLOR_SPACE_TYPE the game chose, or the one Windows gives its format
};
// The development host calls a function of its own, void(const Presented*), for each of them. Hook it by this name.
inline constexpr char kPresented[] = "host: picture shown";

// What the host offers. Every function may be called from any thread while the mod runs.
struct Host {
    void (*log)(const char* line);

    // Sends the game's calls to `target` to `detour` from the moment the mod is running until it stops. `original` then
    // calls the game's own function. False when the place cannot be hooked; the log says why. Use Hook below.
    bool (*hook)(void* target, void* detour, void** original);

    // Runs body(context). False when it faulted: the mod is already being turned off, and the game goes on without it.
    bool (*guard)(void (*body)(void*), void* context);

    // How many calls from the game are inside the mod. It only stops at zero.
    std::atomic<std::int32_t>* inside;

    // A number that can be changed while the game runs. It keeps what was set across versions; the player's build never
    // changes it, but for a row of the VR menu (core/menu_switch.h). Once the right number is known, write it in the code and drop the name.
    const std::atomic<double>* (*value)(const char* name, double initial);

    // Call it once per frame of the game, on the thread that runs the game.
    void (*frame)();

    // A note from the version that stops to the one that starts, such as where the player was looking.
    void (*keep)(const char* note);
    const char* (*kept)();  // "" when there is none

    // Where a function of the game is, by its row of the hook map. The mod gives the bytes, so a version may use rows that
    // the host was not built with. Null when they do not match exactly once; the log says why.
    void* (*find)(const char* name, const char* pattern);
    // The same for what the host knows from the start: decima/signatures.h, and kPresented. Null for any other name.
    void* (*place)(const char* name);

    const wchar_t* folder;  // where the mod may write: never the game's folder

    // At the native render consumer. True confirms the development pair profile for this call.
    // Request false to release that profile. Release always returns false. `eye_scale`, from 0.5 to 1, is the part of its
    // size at which a pair that goes through DLSS is drawn. Another one than in the call before holds from the game's next
    // frame on, and the pair goes on. A pair that does not use DLSS ignores it.
    bool (*stereo_frame)(void* renderer, bool request_pair, float eye_scale) = nullptr;

    // Answers one of the host's own commands, such as the controls, with one line of JSON. Never one of the mod's.
    void (*ask)(const char* request, char* answer, std::size_t size) = nullptr;
};

// What the mod offers. The host calls start and stop in turns, never two at once, and may start a stopped mod again.
struct Mod {
    // False, with the reason in `why`, leaves the game without this mod; nothing it hooked ever ran.
    bool (*start)(const Host& host, char* why, std::size_t size);
    // No call from the game is inside and none will come. Wait for the GPU and let go of everything.
    void (*stop)();
    // Answers a command the host does not know with one line of JSON. False when it is not the mod's either.
    bool (*command)(const char* request, char* answer, std::size_t size);
};

// The one export of a mod DLL: kEntry(contract) gives the mod, or null when it was built with another contract.
inline constexpr char kEntry[] = "ds2vr_mod";
using Entry = const Mod* (*)(std::uint32_t contract);

// The game's own function, as a detour sees it. It remembers its answer, so a fault in the detour after this call does
// not make the game do the same thing twice.
template <typename Signature>
class Original;

template <typename R, typename... A>
class Original<R(A...)> {
public:
    explicit Original(R (*function)(A...)) : function_(function) {}

    R operator()(A... arguments) {
        called_ = true;
        if constexpr (std::is_void_v<R>) {
            function_(arguments...);
        } else {
            answer_.emplace(function_(arguments...));
            return *answer_;
        }
    }

    // What the game gets when the detour gave nothing.
    R Answer(A... arguments) {
        if constexpr (std::is_void_v<R>) {
            if (!called_) function_(arguments...);
        } else {
            return answer_ ? *answer_ : function_(arguments...);
        }
    }

private:
    using Stored = std::conditional_t<std::is_void_v<R>, char, R>;
    R (*function_)(A...);
    bool called_ = false;
    std::optional<Stored> answer_;
};

// One function of the game, answered by R Detour(Original<R(A...)>& original, A... arguments) while the mod runs:
//   live::Hook<CameraHeight>::Set(host, place)
template <auto Detour>
class Hook;

template <typename R, typename... A, R (*Detour)(Original<R(A...)>&, A...)>
class Hook<Detour> {
public:
    static bool Set(const Host& host, void* target) {
        host_ = &host;
        return host.hook(target, reinterpret_cast<void*>(&Enter), reinterpret_cast<void**>(&function_));
    }

private:
    using Stored = std::conditional_t<std::is_void_v<R>, char, R>;
    struct Call {
        Original<R(A...)> original;
        std::tuple<A...> arguments;
        std::optional<Stored> answer;
    };

    static void Run(void* context) {
        Call& call = *static_cast<Call*>(context);
        std::apply(
            [&call](A... arguments) {
                if constexpr (std::is_void_v<R>) {
                    Detour(call.original, arguments...);
                } else {
                    call.answer.emplace(Detour(call.original, arguments...));
                }
            },
            call.arguments);
    }

    // Keep the Call object in a separate frame. Its ASan prologue and epilogue can call the runtime outside this DLL,
    // so both must run while the thread is counted. The gate can see only the instruction pointer before and after.
    static __declspec(noinline) R Inside(A... arguments) {
        Call call{Original<R(A...)>(function_), std::tuple<A...>(arguments...), std::nullopt};
        const bool finished = host_->guard(&Run, &call);
        if constexpr (std::is_void_v<R>) {
            if (!finished) call.original.Answer(arguments...);
        } else {
            if (!finished || !call.answer) call.answer.emplace(call.original.Answer(arguments...));
            return *call.answer;
        }
    }

    static R Enter(A... arguments) {
        static_assert((std::is_trivially_copyable_v<A> && ...) && (std::is_void_v<R> || std::is_trivially_copyable_v<R>));
        auto* count = host_->inside;
        count->fetch_add(1);
        if constexpr (std::is_void_v<R>) {
            Inside(arguments...);
            count->fetch_sub(1);
        } else {
            R answer = Inside(arguments...);
            count->fetch_sub(1);
            return answer;
        }
    }

    static inline const Host* host_ = nullptr;
    static inline R (*function_)(A...) = nullptr;
};

}  // namespace live
