#include "ds2/file_saver.h"

#include <windows.h>

#include <atomic>
#include <utility>

namespace ds2 {
namespace {

// Reserve a new neighbour. A previous session's temporary file or a link at that name must keep its contents.
bool WriteWhole(const std::filesystem::path& path, const std::string& text) {
    if (text.size() > MAXDWORD) return false;
    static std::atomic<unsigned> sequence{};
    const auto neighbour = path.parent_path() / (L"ds2vr-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
        std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++sequence) + L".tmp");
    const auto out = CreateFileW(neighbour.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    const bool saved = WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                       written == text.size() && FlushFileBuffers(out);
    CloseHandle(out);
    if (saved && MoveFileExW(neighbour.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(neighbour.c_str());
    return false;
}

}  // namespace

FileSaver::FileSaver(std::function<void(const std::string& line)> say, Write write)
    : say_(std::move(say)), write_(write ? std::move(write) : Write(WriteWhole)), thread_([this](std::stop_token stop) { Run(stop); }) {}

void FileSaver::Save(const std::filesystem::path& path, std::string text) {
    {
        const std::lock_guard lock(lock_);
        pending_[path] = std::move(text);
    }
    changed_.notify_all();
}

void FileSaver::Flush() {
    std::unique_lock lock(lock_);
    changed_.wait(lock, [this] { return pending_.empty() && !writing_; });
}

// Takes everything that is waiting and writes it with no lock held, so that a text can be handed over while a write is slow. A stop
// that is asked for still lets what is waiting be written: the wait ends with false only when nothing is.
void FileSaver::Run(std::stop_token stop) {
    std::unique_lock lock(lock_);
    while (changed_.wait(lock, stop, [this] { return !pending_.empty(); })) {
        std::map<std::filesystem::path, std::string> taken;
        taken.swap(pending_);
        writing_ = true;
        lock.unlock();
        // This thread is outside the host's guard: a write that throws is said like one that failed, and the game goes on.
        for (const auto& [path, text] : taken) {
            bool written = false;
            try {
                written = write_(path, text);
            } catch (...) {
            }
            if (written || !say_) continue;
            try {
                say_(path.filename().string() + " could not be written");
            } catch (...) {
            }
        }
        lock.lock();
        writing_ = false;
        changed_.notify_all();
    }
}

}  // namespace ds2
