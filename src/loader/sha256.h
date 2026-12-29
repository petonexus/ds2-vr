#pragma once
// Size and SHA-256 of a file, through BCrypt. Both return false and set `error` to the Windows error.
#include <windows.h>

#include <cstdint>
#include <string>

namespace ds2vr {

bool FileSize(const wchar_t* path, std::uint64_t& size, DWORD& error);
// Lowercase hexadecimal, 64 digits. The handle variant rewinds a borrowed file and reads to EOF.
bool Sha256HandleHex(HANDLE file, std::string& hex, DWORD& error);
bool Sha256Hex(const wchar_t* path, std::string& hex, DWORD& error);

}  // namespace ds2vr
