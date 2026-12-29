#include "loader/player_walk.h"

#include <windows.h>

#include <cmath>
#include <string>

#include "core/json.h"
#include "loader/host.h"
#include "loader/live/viewpoint.h"

namespace ds2vr {
namespace {

core::JsonValue Question(Host& host, const char* request) {
    std::string content, error;
    if (host.Ask(request, content)) {
        if (auto result = core::ReadJson(content, error)) return std::move(*result);
    }
    return {};
}

bool Yes(const core::JsonValue& reply, const char* key) {
    const auto* value = reply.Find(key);
    return value && value->IsBool() && value->yes;
}

std::string Menu(const core::JsonValue& reply) {
    const auto* pages = reply.Find("pages");
    if (!(Yes(reply, "known") && Yes(reply, "ready") && pages && pages->IsArray() && pages->items.size() <= 16)) return "null";
    std::string result = "[";
    for (const auto& page : pages->items) {
        if (!page.IsNumber() || page.number < 0 || page.number > 255 || std::trunc(page.number) != page.number) return "null";
        if (result.size() > 1) result += ",";
        result += std::to_string(static_cast<int>(page.number));
    }
    return result + "]";
}

void Publish(const std::filesystem::path& target, const std::string& json) {
    const auto next = target.wstring() + L".next";
    const auto file = CreateFileW(next.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written{};
    const bool ok = json.size() <= 4096 && WriteFile(file, json.data(), static_cast<DWORD>(json.size()), &written, nullptr) && written == json.size();
    CloseHandle(file);
    if (!ok || !MoveFileExW(next.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(next.c_str());
}

}  // namespace

PlayerWalk::PlayerWalk(const std::filesystem::path& home) {
    wchar_t mode[2]{}, location[1024]{};
    if (GetEnvironmentVariableW(L"DS2VR_VERIFY_WALK", mode, 2) != 1 || *mode != L'1') return;
    const auto count = GetEnvironmentVariableW(L"XRSIM_DIR", location, 1024);
    if (!count || count >= 1024) return;
    const std::filesystem::path root(location);
    std::error_code error;
    if (root.is_absolute() && home == root / "profile/AppData/Local/ds2vr" &&
        std::filesystem::is_directory(root / "before-new-game", error))
        target_ = home / "new-game-observation.json";
}

bool PlayerWalk::Body(Host& host, double& distance) {
    if (!started_) {
        started_ = Yes(Question(host, "path start"), "ok");
        return false;
    }
    const auto path = Question(host, "path marks latest");
    const auto* frames = path.Find("frames");
    if (!frames || !frames->IsArray() || frames->items.empty()) return false;
    const auto& row = frames->items.back().items;
    if (row.size() < 29) return false;
    for (auto i : {0, 20, 21, 23, 24})
        if (!row[i].IsNumber() || !std::isfinite(row[i].number)) return false;
    if (row[0].number <= static_cast<double>(last_) || row[0].number > 1e12) return false;
    last_ = static_cast<std::uint64_t>(row[0].number);
    const auto x = row[20].number, y = row[21].number, dx = row[23].number, dy = row[24].number;
    const auto norm = std::hypot(dx, dy);
    if (norm < .5 || norm > 1.1) return false;
    if (!anchored_) {
        x_ = x;
        y_ = y;
        dx_ = dx / norm;
        dy_ = dy / norm;
        ++epoch_;
    }
    distance = (x - x_) * dx_ + (y - y_) * dy_;
    return std::isfinite(distance) && std::abs(distance) < 10;
}

void PlayerWalk::Observe(Host& host, Viewpoint& camera) noexcept try {
    if (target_.empty() || !GetModuleHandleW(L"xrsim.dll")) return;
    const auto status = Question(host, "vr status");
    const auto* state = status.Find("state");
    if (!state || !state->IsString()) return;
    const auto pages = Menu(Question(host, "menu"));
    const bool first = Yes(status, "first_person");
    double distance = 0;
    anchored_ = pages == "[]" && first && state->text == "eyes" && !Yes(status, "panel") &&
                camera.Request(Viewpoint::Action::Status).menu_clear == true && Body(host, distance);
    core::Json proof;
    proof.Add("tick", GetTickCount64()).Add("state", state->text).Raw("pages", pages).Add("first_person", first)
         .Add("faults", host.Now().faults).Add("walk_ready", anchored_).Add("epoch", epoch_);
    if (anchored_) {
        proof.Add("forward_mm", std::llround(1000 * distance));
        // Simulator witness only. Compare the two origins before the first stick movement.
        if (std::abs(x_) < 1e7 && std::abs(y_) < 1e7)
            proof.Add("origin_x_mm", std::llround(1000 * x_)).Add("origin_y_mm", std::llround(1000 * y_));
    }
    for (auto key : {"scene_failed", "scene_flat"}) {
        if (const auto* count = status.Find(key); count && count->IsNumber() && count->number >= 0 && count->number <= 1e9)
            proof.Add(key, static_cast<unsigned>(count->number));
    }
    Publish(target_, proof.Text());
} catch (...) {
    // Let the witness expire. A failed laboratory observation cannot stop the game.
    target_.clear();
}

}  // namespace ds2vr
