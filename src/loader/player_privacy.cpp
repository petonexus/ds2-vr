#include "loader/player_report.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "core/json.h"
#include "core/json_read.h"
#include "loader/log.h"

namespace ds2vr {
namespace {

// Nothing a game, driver or runtime wrote is free text in the export. New fields need a decision here.
constexpr std::string_view kCounts[] = {
    "tracked_controllers", "version", "faults", "ok", "on", "first_person", "display_period_ns", "stereo_unique", "stereo_reused",
    "flat_or_fading", "scene_failed", "scene_flat", "invalid_projection", "pair_intervals", "interval_errors", "present_gaps", "projection_gaps", "eye_percent",
    "xr_failures", "xr_empty", "pairs", "pairs_per_second", "frames", "frames_repeated", "frame_generation", "own_frames",
    "own_made", "own_plain", "own_no_motion", "own_gaps", "own_card_us", "card_busy_percent", "one_eye", "one_eye_single",
    "one_eye_both", "one_eye_yields", "one_eye_made", "one_eye_skipped", "one_eye_card_us", "one_eye_wide", "own_middle",
    "render_scale_percent", "sharpness_percent", "pair_limit_hz", "pair_waits", "gpu_retries", "ofxr_clock", "heads_stale",
    "eye_width", "eye_height", "headset_width", "headset_height", "panel", "breaths", "running", "cargo_label_frames",
    "wrist_frames", "wrist_upper_frames", "spray_pieces", "spray_read", "spray_cased", "spray_worst", "spray_at", "spray_held", "spray_self",
    "spray_grip", "spray_points", "spray_pulls", "spray_fire", "spray_change", "blow_blocked", "blow_escape"
};
constexpr std::string_view kState[] = {"off", "waiting", "screen", "eyes", "stopping", "failed"};
constexpr std::string_view kPicture[] = {"sharp", "whole", "one_eye", "today"};

std::string Positions(const core::JsonValue& value, int levels) {
    if (levels > 0 && value.IsArray() && value.items.size() <= 256) {
        std::string text = "[";
        for (const auto& item : value.items) {
            if (text.size() > 1) text += ",";
            text += Positions(item, levels - 1);
        }
        return text + "]";
    }
    if (value.IsNumber() && std::abs(value.number) <= 1'000'000 && value.number == std::trunc(value.number))
        return std::to_string(static_cast<int>(value.number));
    return "null";
}

bool Contains(std::wstring_view text, std::wstring_view word, std::size_t at) {
    if (word.empty() || at + word.size() > text.size()) return false;
    const auto count = static_cast<int>(word.size());
    return CompareStringOrdinal(text.data() + at, count, word.data(), count, TRUE) == CSTR_EQUAL;
}

// A pasted identity or credential field may put its value on the next line, or wrap it inside quotes.
struct IdentityValue {
    bool waiting = false;
    wchar_t quote = 0;

    // Return the rest of this line. Another field can begin after the closing quote.
    std::wstring_view Continue(std::wstring_view text) {
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == L'\\') ++i;
            else if (text[i] == quote) {
                quote = 0;
                return text.substr(i + 1);
            }
        }
        return {};
    }

    std::wstring_view Begin(std::wstring_view text) {
        const auto first = text.find_first_not_of(L" \t");
        waiting = first == text.npos;
        if (waiting) return {};
        if (text[first] != L'"' && text[first] != L'\'') return text.substr(first);
        quote = text[first];
        return Continue(text.substr(first + 1));
    }
};

bool IdentityLine(std::wstring_view line, IdentityValue& value) {
    bool redact = value.quote || value.waiting;
    if (value.quote) line = value.Continue(line);
    else if (value.waiting) line = value.Begin(line);
    // A pasted field may follow a log prefix, or be quoted as in JSON and Steam's VDF.
    constexpr std::wstring_view delimiters = L" \t\"'[{,]";
    for (std::size_t start = 0; start < line.size(); ++start) {
        const auto before = start ? line[start - 1] : L' ';
        if (delimiters.find(before) == delimiters.npos || delimiters.find(line[start]) != delimiters.npos) continue;
        for (const std::wstring_view label : {L"steam", L"steamid", L"account", L"accountname", L"account_name", L"account name", L"conta", L"login",
                L"user", L"username", L"user_name", L"usuário", L"usuario", L"persona", L"personaname", L"persona_name",
                L"persona name", L"display name", L"displayname", L"display_name", L"nickname", L"apelido", L"name", L"nome",
                L"password", L"senha", L"obs_password", L"server_password", L"token", L"access_token", L"refresh_token",
                L"x-launcher-token", L"x-ds2vr", L"authorization", L"proxy-authorization", L"cookie", L"set-cookie",
                L"api_key", L"api-key", L"apikey", L"client_secret"}) {
            if (!Contains(line, label, start)) continue;
            auto end = start + label.size();
            const bool quoted = (before == L'"' || before == L'\'') && end < line.size() && line[end] == before;
            if (quoted) ++end;
            const auto split = line.find_first_not_of(L" \t", end);
            if (split == line.npos) {
                if (!quoted || line.find_first_not_of(L" \t") != start - 1) continue;
                value.waiting = true;  // a quoted VDF key on a line of its own
                return true;
            }
            std::wstring_view rest;
            if (line[split] == L':' || line[split] == L'=') rest = value.Begin(line.substr(split + 1));
            else if (quoted && split > end && line[split] == before) rest = value.Begin(line.substr(split));
            else continue;
            redact = true;
            start = line.size() - rest.size() - 1;
            break;
        }
    }
    return redact;
}

}  // namespace

std::string PrivateSample(std::string_view line, bool hands) {
    std::string error;
    const auto root = core::ReadJson(line, error);
    if (!root || !root->IsObject()) return {};
    core::Json out;
    bool checkout = false;
    for (const auto& [key, value] : root->members) {
        // A development session can have the same counters and legacy file name. Old Player lines have no tag.
        if (key == "checkout") {
            if (checkout || !value.IsString() || value.text != "player") return {};
            checkout = true;
            continue;
        }
        if ((key == "at" || key == "sample_tick_ms") && value.IsNumber() && value.number >= 0 && value.number < 1e12) {
            if (key == "at") out.Raw(key, std::to_string(value.number));
            else out.Add(key, static_cast<std::uint64_t>(value.number));
        } else if (std::ranges::find(kCounts, key) != std::end(kCounts)) {
            if (value.IsBool()) out.Add(key, value.yes);
            else if ((key == "spray_worst" || key == "spray_at") && value.IsNull()) out.Raw(key, "null");
            else if (value.IsNumber() && std::abs(value.number) < 1e14) out.Add(key, value.number);
        } else if (key == "state" && std::ranges::find(kState, value.text) != std::end(kState)) out.Add(key, value.text);
        else if (key == "picture_form" && std::ranges::find(kPicture, value.text) != std::end(kPicture)) out.Add(key, value.text);
        else if (key == "incidents" && value.IsArray() && !value.items.empty()) out.Raw("incidents", R"(["problem"])");
        else if (key == "arms_log" && hands && value.IsObject()) {
            if (const auto* poses = value.Find("poses")) out.Raw("arms_log", core::Json().Raw("poses", Positions(*poses, 3)).Text());
        }
    }
    return out.Text() + "\n";
}

// A description is the only text a player can add. Drop paths, accounts, labelled credentials and long numbers.
// Compare the Windows login in Unicode, independently of case, including inside a word.
std::string PrivateDescription(std::string_view text, std::wstring_view username, std::wstring_view profile) {
    if (text.empty() || text.size() > 8192 || username.empty()) return {};
    const int length = static_cast<int>(text.size());
    std::wstring wide(text.size(), L'\0');
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, wide.data(), length);
    if (count <= 0) return {};
    wide.resize(count);
    std::wstring answer;
    IdentityValue value;
    for (std::size_t start = 0; start < wide.size();) {
        const auto end = std::min(wide.size(), wide.find_first_of(L"\r\n", start));
        const auto row = std::wstring_view(wide).substr(start, end - start);
        start = end + 1;
        if (row.empty()) continue;
        std::wstring safe;
        bool redact = IdentityLine(row, value) || row.find_first_of(L"\\/<>@") != row.npos;
        unsigned digits = 0;
        for (std::size_t i = 0; i < row.size() && !redact;) {
            if (Contains(row, L"steam", i) || Contains(row, L"[U:", i) || Contains(row, L"%5c", i) || Contains(row, L"%2f", i)) {
                redact = true;
                break;
            }
            const auto lengthToHide = std::max(Contains(row, username, i) ? username.size() : 0,
                                               Contains(row, profile, i) ? profile.size() : 0);
            if (lengthToHide) {
                safe += L"[…]";
                i += lengthToHide;
                continue;
            }
            const wchar_t c = row[i++];
            if (c >= L'0' && c <= L'9') ++digits;
            if (digits >= 7 || c < L' ') redact = true;
            safe += c;
        }
        answer += redact ? L"[…]" : safe;
        answer += L"\r\n";
    }
    return Utf8(answer);
}

}  // namespace ds2vr
