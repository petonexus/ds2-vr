#include "ds2/vr_photo.h"

#include <windows.h>
#include <shlobj.h>
#include <userenv.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <system_error>
#include <utility>

namespace ds2 {
namespace {

bool Done(const auto& future) { return future.valid() && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

// A name by the clock, and a number after it for a second photo in the same second.
std::filesystem::path NewFile(const std::filesystem::path& folder) {
    SYSTEMTIME at;
    GetLocalTime(&at);
    wchar_t name[48];
    swprintf_s(name, L"%04u-%02u-%02u %02u.%02u.%02u", at.wYear, at.wMonth, at.wDay, at.wHour, at.wMinute, at.wSecond);
    std::error_code ignored;
    for (unsigned i = 1; i < 100; ++i) {
        const auto file = folder / (i == 1 ? std::wstring(name) + L".png" : name + (L" (" + std::to_wstring(i) + L").png"));
        if (!std::filesystem::exists(file, ignored)) return file;
    }
    return {};
}

// Small enough for the wrist, with a border that keeps it apart from the world behind it.
std::vector<std::uint32_t> SmallOf(const render::Snapshot& snapshot) {
    constexpr UINT wide = VrPhoto::kSmallWidth, high = VrPhoto::kSmallHeight, border = 8;
    const auto inside = snapshot.Small(wide - 2 * border, high - 2 * border);
    if (inside.empty()) return {};
    std::vector<std::uint32_t> pixels(std::size_t{wide} * high, 0xFFE6E6E6);  // the same grey in either order of bytes
    for (UINT y = 0; y < high - 2 * border; ++y)
        std::copy_n(inside.begin() + std::ptrdiff_t{y} * (wide - 2 * border), wide - 2 * border, pixels.begin() + std::ptrdiff_t{y + border} * wide + border);
    return pixels;
}

std::filesystem::path Known(REFKNOWNFOLDERID id) {
    PWSTR text = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &text))) path = text;
    CoTaskMemFree(text);
    return path;
}

// His own Pictures, wherever he moved them. The known folder follows the USERPROFILE of the process, which every session of the
// project's launcher changes. So the place is read as Windows keeps it, and opened with the variables of the user himself.
std::filesystem::path HisPictures() {
    wchar_t kept[1024]{}, open[1024]{};
    DWORD size = sizeof kept;
    HANDLE token = nullptr;
    const bool read = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", L"My Pictures",
                                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, kept, &size) == ERROR_SUCCESS &&
                      OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_IMPERSONATE, &token) &&
                      ExpandEnvironmentStringsForUserW(token, kept, open, static_cast<DWORD>(std::size(open)));
    if (token) CloseHandle(token);
    const std::filesystem::path path = read ? open : L"";
    if (path.is_absolute()) return path;
    const auto own = Known(FOLDERID_Profile);
    return own.empty() ? own : own / L"Pictures";
}

}  // namespace

std::optional<render::Snapshot::Part> PhotoPart(const XrFovf& fov, PhotoSize picture, PhotoSize image) {
    const float left = -std::tan(fov.angleLeft), right = std::tan(fov.angleRight), up = std::tan(fov.angleUp), down = -std::tan(fov.angleDown);
    if (!(left > .1f && right > .1f && up > .1f && down > .1f && left < 10 && right < 10 && up < 10 && down < 10)) return {};
    if (!picture.width || !picture.height || picture.width > image.width || picture.height > image.height) return {};
    const auto [width, height] = picture;
    const float wide = width / (left + right), high = height / (up + down);  // pixels for each unit of the tangent
    const float half = std::min({left, right, std::min(up, down) * 4 / 3});
    render::Snapshot::Part part;
    part.width = static_cast<UINT>(2 * half * wide) & ~1u;
    part.height = static_cast<UINT>(2 * half * .75f * high) & ~1u;
    part.x = static_cast<UINT>((left - half) * wide), part.y = static_cast<UINT>((up - half * .75f) * high);
    if (part.width < 64 || part.height < 64) return {};
    part.width = std::min(part.width, width - part.x), part.height = std::min(part.height, height - part.y);
    part.x += (image.width - width) / 2, part.y += (image.height - height) / 2;
    return part;
}

PhotoSize SizeOf(const render::Snapshot::Part& part) {
    const UINT wide = std::max(part.width, part.height * 4 / 3) / 4 * 4;
    return {wide, wide / 4 * 3};
}

std::filesystem::path PicturesFor(bool headset, const std::filesystem::path& profile, const std::filesystem::path& own, const std::filesystem::path& his) {
    std::error_code ignored;
    if (headset || profile.empty() || own.empty() || profile == own || std::filesystem::equivalent(profile, own, ignored)) return his;
    return profile / L"Pictures";
}

std::filesystem::path PhotoFolder() {
    wchar_t text[MAX_PATH]{};
    const auto size = GetEnvironmentVariableW(L"USERPROFILE", text, MAX_PATH);
    const std::filesystem::path profile = size && size < MAX_PATH ? text : L"";
    const auto pictures = PicturesFor(GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0) != 0, profile, Known(FOLDERID_Profile), HisPictures());
    return pictures.empty() ? pictures : pictures / L"Death Stranding 2 VR";
}

VrPhoto::Written VrPhoto::Write(const render::Snapshot& snapshot, PhotoSize size, const std::filesystem::path& folder, std::atomic<unsigned>& saved) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    std::string error;
    std::error_code failed;
    if (folder.empty()) error = "Windows names no folder for pictures";
    else if (std::filesystem::create_directories(folder, failed); failed) error = "the folder for photos cannot be made";
    const auto file = error.empty() ? NewFile(folder) : std::filesystem::path{};
    if (error.empty() && file.empty()) error = "no free name for the photo";
    if (error.empty() && !snapshot.Save(file, error, false, size.width, size.height)) std::filesystem::remove(file, failed);  // half a picture is none
    auto thumb = error.empty() ? SmallOf(snapshot) : std::vector<std::uint32_t>{};
    if (com) CoUninitialize();
    if (!error.empty()) return {"photo: not saved", {}};  // the reason may name the player's folder, which stays out of the log
    ++saved;
    return {"photo: saved " + file.filename().string(), std::move(thumb)};
}

void VrPhoto::Ask(std::uint64_t now) {
    if (step_ == Step::Rests || step_ == Step::Later) step_ = Step::Wanted, asked_at_ = now;
}

void VrPhoto::AskSoon(std::uint64_t now) {
    if (step_ == Step::Rests || step_ == Step::Later) step_ = Step::Later, asked_at_ = now + kSoonMs, said_ = 0;
}

unsigned VrPhoto::left(std::uint64_t now) const {
    return step_ == Step::Later && now < asked_at_ ? static_cast<unsigned>((asked_at_ - now + 999) / 1000) : 0;
}

void VrPhoto::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const XrFovf& fov, PhotoSize picture) {
    if (step_ != Step::Wanted && step_ != Step::Prepares) return;
    const auto shape = image->GetDesc();
    if (step_ == Step::Wanted) {
        const auto part = PhotoPart(fov, picture, {static_cast<UINT>(shape.Width), shape.Height});
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        if (!part || FAILED(image->GetDevice(IID_PPV_ARGS(&device)))) return;
        shape_ = shape, part_ = *part;
        prepared_ = std::async(std::launch::async, [device, shape, part = *part] {
            std::string error;
            std::shared_ptr<render::Snapshot> snapshot = render::Snapshot::Prepare(device.Get(), shape, part, error);
            return std::pair(std::move(snapshot), std::move(error));
        });
        step_ = Step::Prepares;
        return;
    }
    // The memory is there two or three pictures later. Another size of picture meanwhile ends in Follow's time limit.
    if (!Done(prepared_) || shape.Width != shape_.Width || shape.Height != shape_.Height || shape.Format != shape_.Format) return;
    snapshot_ = prepared_.get().first;
    if (!snapshot_) return;
    snapshot_->Copy(list, image, 0, D3D12_RESOURCE_STATE_RENDER_TARGET);
    step_ = Step::Copied;
}

void VrPhoto::Submitted(bool ran, UINT64 number) {
    if (step_ != Step::Copied) return;
    if (!ran) {
        step_ = Step::Rests;
        snapshot_.reset();
        return;
    }
    number_ = number;
    shutter_ = true;
    step_ = Step::Sent;
}

std::string VrPhoto::Follow(std::uint64_t now, const std::function<bool(UINT64)>& finished) {
    if (step_ == Step::Later) {
        if (const auto number = left(now); number && number != said_) said_ = number, counted_ = true;
        if (now >= asked_at_) step_ = Step::Wanted;
    }
    if (step_ == Step::Sent && finished(number_)) {
        written_ = std::async(std::launch::async, [snapshot = std::move(snapshot_), size = SizeOf(part_), folder = folder_, &saved = saved_] {
            return Write(*snapshot, size, folder(), saved);
        });
        step_ = Step::Writes;
    }
    if (step_ == Step::Writes && Done(written_)) {
        step_ = Step::Rests;
        auto [line, thumb] = written_.get();
        if (!thumb.empty()) small_ = std::move(thumb);
        return line;
    }
    const bool waits = step_ == Step::Wanted || step_ == Step::Prepares;
    if (waits && now - asked_at_ > kWaitsMs && (!prepared_.valid() || Done(prepared_))) {
        prepared_ = {};
        step_ = Step::Rests;
        return "photo: no picture of the world to take";
    }
    return {};
}

void VrPhoto::Close() {
    prepared_ = {}, written_ = {};  // each waits for its thread
    snapshot_.reset();
    step_ = Step::Rests;
    shutter_ = counted_ = false;
    small_.clear();
}

}  // namespace ds2
