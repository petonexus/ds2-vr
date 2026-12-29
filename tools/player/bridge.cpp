// Inspect the optional tray's OpenXR registration. Never load the library or change the player's OFXR settings.
#include "app.h"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/json_read.h"

namespace player {
namespace {

bool Amd64Library(const fs::path& file) {
    if (!Regular(file)) return false;
    std::ifstream stream(file, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    stream.read(reinterpret_cast<char*>(&dos), sizeof dos);
    if (!stream || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 64) return false;
    IMAGE_NT_HEADERS64 head{};
    stream.seekg(dos.e_lfanew);
    stream.read(reinterpret_cast<char*>(&head), sizeof head);
    return stream && head.Signature == IMAGE_NT_SIGNATURE && head.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           (head.FileHeader.Characteristics & IMAGE_FILE_DLL) && head.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
}

bool FrameLayer(const fs::path& manifest) try {
    auto name = manifest.filename().wstring();
    for (auto& c : name) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    if (!name.ends_with(L".json") || name.find(L"foveated") != name.npos ||
        (name.find(L"ofxrbridge") == name.npos && name.find(L"framebridge") == name.npos)) return false;
    RequireLocal(manifest.parent_path());
    std::string error;
    const auto root = core::ReadJson(Read(manifest, 65536), error);
    const auto* layer = root ? root->Find("api_layer") : nullptr;
    const auto* title = layer ? layer->Find("name") : nullptr;
    const auto* file = layer ? layer->Find("library_path") : nullptr;
    if (!title || title->text != "XR_APILAYER_OFXRBridge" || !file || !file->IsString()) return false;
    const auto allowed = [&](std::string_view key, bool required) {
        const auto* variable = layer->Find(key);
        if (!variable) return true;
        if (!variable->IsString() || variable->text.empty() || variable->text.find('\0') != variable->text.npos) return false;
        SetLastError(ERROR_SUCCESS);
        const bool present = GetEnvironmentVariableA(variable->text.c_str(), nullptr, 0) || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
        return present == required;
    };
    if (!allowed("disable_environment", false) || !allowed("enable_environment", true)) return false;
    const auto library = (manifest.parent_path() / DecodePath(file->text)).lexically_normal();
    if (_wcsicmp(library.filename().c_str(), L"XR_APILAYER_XRFrameBridge_diagnostic.dll") != 0) return false;
    RequireLocal(library.parent_path());
    return Amd64Library(library);
} catch (const std::exception&) {
    return false;
}

std::string_view GameSetting(const fs::path& profile) try {
    RequireLocal(profile.parent_path());
    std::istringstream input(Read(profile, 256 * 1024));
    const auto trim = [](std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r");
        if (first == text.npos) return std::string_view{};
        return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
    };
    bool in_section = false;
    std::string_view setting = "registered";
    for (std::string row; std::getline(input, row);) {
        if (row.find('\0') != row.npos) return "registered";
        if (row.starts_with("\xef\xbb\xbf")) row.erase(0, 3);
        for (auto& c : row) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        auto text = trim(row);
        if (text.starts_with('[')) in_section = text == "[ofxr]";
        const auto at = text.find('=');
        if (!in_section || at == text.npos || trim(text.substr(0, at)) != "enabled") continue;
        if (setting != "registered") return "registered";
        const auto value = trim(text.substr(at + 1));
        if (value != "0" && value != "1") return "registered";
        setting = value == "1" ? "enabled" : "disabled";
    }
    return setting;
} catch (const std::exception&) {
    return "registered";
}

}  // namespace

std::string_view ExternalOfxr(const Files& files) {
    if (!std::ranges::any_of(ImplicitLayers(), FrameLayer)) return "off";
    return GameSetting(files.home.parent_path() / "ofxr-bridge" / "Profiles" / (files.executable + L".ini"));
}

}  // namespace player
