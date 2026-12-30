#include "ds2/dlss_frames.h"

#include <cstdio>

namespace {

using decima::dlss::Size;
using ds2::DlssFrames;
using ds2::DlssSourceScope;

DlssFrames::Input Input(Size size, std::uint64_t id) {
    return {size, {}, {id, 10}, id ? 20 : 0};
}

bool SharedWarnings() {
    DlssFrames frames;
    return frames.FirstShared(false) && !frames.FirstShared(false) &&
           frames.FirstShared(true) && !frames.FirstShared(true) && DlssFrames{}.FirstShared(true);
}

bool ConsumeOnce() {
    DlssFrames frames;
    constexpr Size small{1840, 1040}, large{3072, 1728};
    int token{}, other{};
    const auto original = frames.Remember(&token, Input(small, 1));
    frames.SetSky(original, decima::sky::Transfer{small, {}});
    frames.Remember(&other, Input(large, 0));
    const auto first = frames.Take(&token);
    const auto repeated = frames.Take(&token);
    const auto queued = frames.Take(&other);
    frames.Remember(&token, {large, {}, {2, 30}, 40});
    const auto reused = frames.Take(&token);
    return first.drawn == small && first.sky && queued.drawn == large
        && reused.drawn == large && !reused.sky && !repeated.drawn.width && !repeated.sky
        && first.draw.id == 1 && first.constants_at == 20 && !queued.draw.id
        && !repeated.draw.id && !repeated.constants_at && reused.draw.id == 2 && reused.constants_at == 40;
}

bool ReuseFreeSlot() {
    ds2::DlssFrames frames;
    int token[6]{};
    constexpr decima::dlss::Size draw{1840, 1040};
    for (int i = 0; i < 5; ++i) frames.Remember(&token[i], Input(draw, i + 1));
    if (frames.Take(&token[1]).draw.id != 2) return false;
    frames.Remember(&token[5], Input(draw, 6));
    for (int i : {0, 2, 3, 4, 5}) {
        if (frames.Take(&token[i]).draw.id != i + 1) return false;
    }
    return !frames.Take(&token[1]).draw.id;
}

bool RefreshFullSlot() {
    ds2::DlssFrames frames;
    int token[6]{};
    constexpr decima::dlss::Size small{1840, 1040}, large{3072, 1728};
    for (int i = 0; i < 5; ++i) frames.Remember(&token[i], Input(small, i + 1));
    const auto refreshed = frames.Remember(&token[0], Input(large, 11));
    frames.SetSky(refreshed, decima::sky::Transfer{large, {}});
    frames.Remember(&token[5], Input(small, 6));
    const auto a = frames.Take(&token[0]);
    return a.drawn == large && a.draw.id == 11 && a.sky && !frames.Take(&token[1]).draw.id
        && frames.Take(&token[2]).draw.id == 3 && frames.Take(&token[5]).draw.id == 6;
}

bool DelayedSky() {
    DlssFrames frames;
    int token{}, flat{};
    constexpr Size draw{1840, 1040};
    const auto old = frames.Remember(&token, Input(draw, 1));
    frames.Forget(&flat);
    if (frames.Take(&token).draw.id != 1) return false;
    frames.Remember(&token, Input(draw, 2));
    frames.SetSky(old, decima::sky::Transfer{draw, {}});
    const auto refreshed = frames.Take(&token);
    if (refreshed.draw.id != 2 || refreshed.sky) return false;
    frames.Remember(&token, Input(draw, 3));
    frames.Forget(&token);  // a native constants call supersedes only this token
    return !frames.Take(&token).drawn.width;
}

bool ScopedCamera() {
    DlssFrames frames;
    int token{};
    constexpr Size full{1840, 1040}, flat{3072, 1728};
    std::optional<decima::sky::Stereo> prepared, no_camera;
    {
        prepared = decima::sky::Stereo{1, {}};
        DlssSourceScope cancelled(full, prepared, {1, 10});
    }
    if (prepared || DlssSourceScope::Current()) return false;
    {
        prepared = decima::sky::Stereo{2, {}};
        DlssSourceScope pair(full, prepared, {2, 20});
        {
            DlssSourceScope nested(flat, no_camera, {});
            auto* active = DlssSourceScope::Current();
            if (active->draw().id || active->drawn() != flat || active->TakeCamera()) return false;
        }
        auto* active = DlssSourceScope::Current();
        const auto camera = active->TakeCamera();
        if (!camera || camera->serial != 2 || active->TakeCamera() || active->draw().id != 2 || active->drawn() != full)
            return false;
        frames.Remember(&token, {full, decima::sky::Transfer{full, {}}, active->draw(), 25});
    }
    DlssSourceScope newer(flat, no_camera, {3, 30});
    const auto delayed = frames.Take(&token);
    return delayed.draw.id == 2 && delayed.drawn == full && delayed.sky && delayed.constants_at == 25;
}

bool MiddleGoesWithItsFrame() {
    DlssFrames frames;
    int token{}, other{};
    constexpr Size draw{2144, 1208};
    constexpr decima::dlss::MiddleSize small{0, {1184, 1088}}, large{3, {1472, 1360}};
    const auto first = frames.Remember(&token, Input(draw, 1)), second = frames.Remember(&other, Input(draw, 2));
    frames.SetSky(first, decima::sky::Transfer{draw, {}}, small);
    frames.SetSky(second, decima::sky::Transfer{draw, {}}, large);
    if (frames.Take(&token).middle != small || frames.Take(&token).middle) return false;
    frames.Remember(&token, Input(draw, 3));
    frames.SetSky(first, decima::sky::Transfer{draw, {}}, small);  // too late: another frame has its place
    const auto third = frames.Take(&token);
    return third.draw.id == 3 && !third.middle && frames.Take(&other).middle == large;
}

// The slider goes from one quality to another and back. The DLSS of the first is still there, with the picture it saw last.
bool MiddleStartsAnewAfterAGap() {
    constexpr decima::dlss::MiddleSize small{0, {1184, 1088}}, large{3, {1472, 1360}};
    ds2::MiddleHistory history;
    const auto pair = [&](decima::dlss::MiddleSize size) {
        history.Next();
        const bool on = history.Follows(size);
        history.Miss(), history.Made(size);
        return on;
    };
    if (pair(small) || !pair(small)) return false;  // from pair to pair it goes on
    history.Next(), history.Miss();                 // a picture without middles, as whenever a pair starts
    if (pair(small) || !pair(small)) return false;
    history.Next();
    if (!history.Follows(small)) return false;
    history.Miss();  // told of, and then not made
    return !pair(small) && !pair(large) && pair(large) && !pair(small);
}

// The constants of a picture come before DLSS worked on the one before.
bool MiddleSeesAGapAhead() {
    constexpr decima::dlss::MiddleSize size{0, {1184, 1088}};
    ds2::MiddleHistory history;
    const auto told = [&] { return history.Next(), history.Follows(size); };
    const auto made = [&] { history.Miss(), history.Made(size); };
    if (told()) return false;
    told(), made();
    if (!told()) return false;  // steady, though DLSS is a picture behind
    made();
    history.Next();             // one without middles
    made();
    const bool after_gap = told();
    history.Miss();
    const bool then = told();
    made();
    return !after_gap && !then && told();
}

}  // namespace

int main() {
    if (!SharedWarnings()) return std::fputs("a previous DLSS warning hid the size issue\n", stderr), 1;
    const bool once = ConsumeOnce(), free_slot = ReuseFreeSlot(), refresh = RefreshFullSlot();
    const bool delayed = DelayedSky(), scoped = ScopedCamera();
    const bool middle = MiddleGoesWithItsFrame(), anew = MiddleStartsAnewAfterAGap() && MiddleSeesAGapAhead();
    if (!once) std::fputs("DLSS frame input must be consumed once\n", stderr);
    if (!free_slot) std::fputs("a new token evicted pending constants even though a slot was free\n", stderr);
    if (!refresh) std::fputs("a new token evicted refreshed constants instead of the oldest registration\n", stderr);
    if (!delayed) std::fputs("a stale registration changed another token's sky or constants\n", stderr);
    if (!scoped) std::fputs("a cancelled or nested consumer changed a separate token's draw or sky\n", stderr);
    if (!middle) std::fputs("the size of the middles did not stay with its frame\n", stderr);
    if (!anew) std::fputs("the middles went on from a picture that was not the one before\n", stderr);
    return middle && anew && once && free_slot && refresh && delayed && scoped ? 0 : 1;
}
