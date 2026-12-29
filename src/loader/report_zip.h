// A sequential, uncompressed ZIP of a handful of known UTF-8 files. No shell, other program or second copy of the recording.
#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ds2vr {

class ReportZip {
public:
    explicit ReportZip(const std::filesystem::path& path) : path_(path), pending_(path.wstring() + L".partial") {
        file_ = CreateFileW(pending_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create a report");
    }
    ReportZip(const ReportZip&) = delete;
    ReportZip& operator=(const ReportZip&) = delete;
    ~ReportZip() {
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        if (!done_) DeleteFileW(pending_.c_str());
    }

    void Begin(const std::string& name) {
        if (active_ || name.empty() || name.size() > 100 || files_.size() >= 32 ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.") != name.npos || name.front() == '.')
            throw std::runtime_error("invalid report entry");
        files_.push_back({name, position_});
        Four(0x04034b50);
        Header(files_.back());
        Write(name);
        active_ = true;
        crc_ = 0xffffffff;
    }

    void Append(std::string_view data) {
        if (!active_) throw std::runtime_error("missing report entry");
        static constexpr auto table = [] {
            std::array<std::uint32_t, 256> values{};
            for (std::uint32_t n = 0; n < values.size(); ++n) {
                auto c = n;
                for (unsigned b = 0; b < 8; ++b) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
                values[n] = c;
            }
            return values;
        }();
        for (unsigned char c : data) crc_ = table[(crc_ ^ c) & 255u] ^ (crc_ >> 8);
        Write(data);
        files_.back().size += static_cast<std::uint32_t>(data.size());
    }

    void End() {
        if (!active_) throw std::runtime_error("missing report entry");
        auto& file = files_.back();
        file.crc = ~crc_;
        Four(0x08074b50);
        Four(file.crc);
        Four(file.size);
        Four(file.size);
        active_ = false;
    }

    void Add(const std::string& name, std::string_view data) {
        Begin(name);
        Append(data);
        End();
    }

    void Finish() {
        if (active_ || files_.empty()) throw std::runtime_error("incomplete report");
        const auto start = position_;
        for (const auto& file : files_) {
            Four(0x02014b50);
            Two(20);
            Header(file);
            Two(0);
            Two(0);
            Two(0);
            Four(0);
            Four(file.offset);
            Write(file.name);
        }
        const auto size = position_ - start;
        Four(0x06054b50);
        Four(0);
        Two(static_cast<std::uint32_t>(files_.size()));
        Two(static_cast<std::uint32_t>(files_.size()));
        Four(size);
        Four(start);
        Two(0);
        if (!FlushFileBuffers(file_)) throw std::runtime_error("cannot save report");
        CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
        if (!MoveFileExW(pending_.c_str(), path_.c_str(), MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("cannot finish report");
        done_ = true;
    }

private:
    struct Entry {
        std::string name;
        std::uint32_t offset, crc = 0, size = 0;
    };
    void Header(const Entry& file) {
        Two(20);
        Two(0x808);  // UTF-8, sizes follow the data
        Two(0);
        Two(0);
        Two(0x5821);  // DOS date 2024-01-01
        Four(file.crc);
        Four(file.size);
        Four(file.size);
        Two(static_cast<std::uint32_t>(file.name.size()));
        Two(0);
    }
    void Write(std::string_view bytes) {
        DWORD done = 0;
        if (bytes.size() > 256'000'000u - position_ ||
            !WriteFile(file_, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr) || done != bytes.size())
            throw std::runtime_error("could not write report");
        position_ += done;
    }
    void Two(std::uint32_t n) { Write({reinterpret_cast<const char*>(&n), 2}); }
    void Four(std::uint32_t n) { Write({reinterpret_cast<const char*>(&n), 4}); }

    std::filesystem::path path_, pending_;
    HANDLE file_{INVALID_HANDLE_VALUE};
    std::vector<Entry> files_;
    std::uint32_t position_ = 0, crc_ = 0;
    bool active_ = false, done_ = false;
};

}  // namespace ds2vr
