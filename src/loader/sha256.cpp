#include "loader/sha256.h"

#include <bcrypt.h>

#include <memory>
#include <vector>

namespace ds2vr {
namespace {

struct HandleCloser {
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using FileHandle = std::unique_ptr<void, HandleCloser>;

// The game may be running, so share every way that does not change the file.
FileHandle OpenToRead(const wchar_t* path, DWORD& error) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) error = GetLastError();
    return FileHandle(file == INVALID_HANDLE_VALUE ? nullptr : file);
}

bool Failed(NTSTATUS status, DWORD& error) {
    if (BCRYPT_SUCCESS(status)) return false;
    error = static_cast<DWORD>(status);
    return true;
}

// Streams the whole file into the hash, a megabyte at a time.
bool Feed(HANDLE file, BCRYPT_HASH_HANDLE hash, DWORD& error) {
    std::vector<UCHAR> buffer(1 << 20);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) {
            error = GetLastError();
            return false;
        }
        if (got == 0) return true;  // the end of the file
        if (Failed(BCryptHashData(hash, buffer.data(), got, 0), error)) return false;
    }
}

}  // namespace

bool FileSize(const wchar_t* path, std::uint64_t& size, DWORD& error) {
    FileHandle file = OpenToRead(path, error);
    LARGE_INTEGER bytes;
    if (!file || !GetFileSizeEx(file.get(), &bytes)) {
        if (file) error = GetLastError();
        return false;
    }
    size = static_cast<std::uint64_t>(bytes.QuadPart);
    return true;
}

bool Sha256Hex(const wchar_t* path, std::string& hex, DWORD& error) {
    FileHandle file = OpenToRead(path, error);
    return file && Sha256HandleHex(file.get(), hex, error);
}

bool Sha256HandleHex(HANDLE file, std::string& hex, DWORD& error) {
    if (!SetFilePointerEx(file, {}, nullptr, FILE_BEGIN)) {
        error = GetLastError();
        return false;
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (Failed(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0), error)) return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = !Failed(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0), error);
    ok = ok && Feed(file, hash, error);
    UCHAR digest[32] = {};
    if (ok) ok = !Failed(BCryptFinishHash(hash, digest, sizeof digest, 0), error);
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok) return false;

    static constexpr char kDigits[] = "0123456789abcdef";
    hex.clear();
    for (UCHAR byte : digest) {
        hex += kDigits[byte >> 4];
        hex += kDigits[byte & 15];
    }
    return true;
}

}  // namespace ds2vr
