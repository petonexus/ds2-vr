// The renderer and the Player use the same refusal messages. Only closed codes enter support reports.
#pragma once

#include <string>
#include <string_view>

namespace core {

// Only the Player's latched refusal is authoritative. Runtime failures can be
// retried, and the development renderer can log "FSR refused" independently.
struct FsrStop {
    static constexpr std::string_view kPrefix = "fsr stopped ";

    static constexpr const char* kAdapter = "VR stopped. The headset and game are on different graphics cards.";
    static constexpr const char* kLostAdapter = "VR stopped. Could not confirm the original AMD FSR graphics card.";
    static constexpr const char* kProtect = "VR stopped. Desktop graphics settings could not be protected.";
    static constexpr const char* kMemory = "VR stopped. There is too little available video memory for both FSR eyes.";
    static constexpr const char* kUnavailable = "VR stopped. The game's AMD FSR upscaler is unavailable.";
    static constexpr const char* kCompletion = "VR stopped. The card cannot confirm completion of AMD FSR work.";
    static constexpr const char* kObserve = "VR stopped. The game's AMD FSR functions could not be observed.";
    static constexpr const char* kChanged = "VR stopped. The game's AMD FSR capabilities changed.";
    static constexpr const char* kProfile = "VR stopped. The game's AMD FSR profile could not be confirmed.";
    static constexpr const char* kUnmatched = "VR stopped. AMD FSR did not deliver matching stereo pairs.";
    static constexpr const char* kFrame = "VR stopped. Missing AMD FSR frame.";
    static constexpr const char* kConstants = "VR stopped. Missing AMD FSR camera constants.";
    static constexpr const char* kImages = "VR stopped. Missing AMD FSR images.";
    static constexpr const char* kShift = "VR stopped. The AMD FSR camera shift was unavailable.";
    static constexpr const char* kCamera = "VR stopped. AMD FSR did not receive the camera for this pair.";
    static constexpr const char* kIncomplete = "VR stopped. AMD FSR could not complete both eyes. Check ds2vr.log for the reason.";
    static constexpr const char* kRestore = "VR stopped. Desktop graphics options could not be restored.";
    static constexpr const char* kTeardown = "VR stopped. AMD FSR context teardown was not confirmed.";

    struct Rule { std::string_view failure, code; };
    static constexpr Rule kRules[] = {
        {kAdapter, "adapter"},
        {kLostAdapter, "card_lost"},
        {kProtect, "protect"},
        {kMemory, "memory"},
        {kUnavailable, "setup"},
        {kCompletion, "setup"},
        {kObserve, "setup"},
        {kChanged, "setup"},
        {kProfile, "setup"},
        {kUnmatched, "pairs"},
        {kFrame, "pairs"},
        {kConstants, "pairs"},
        {kImages, "pairs"},
        {kShift, "pairs"},
        {kCamera, "pairs"},
        {kIncomplete, "pairs"},
        {kRestore, "restore"},
        {kTeardown, "teardown"},
    };

    bool reported = false;
    std::string Once(const char* failure, bool second_eye = true) {
        if (!failure || reported) return {};
        reported = true;
        for (const auto& rule : kRules) {
            if (rule.failure != failure) continue;
            // Without the secondary view, the host never requested a graphics guard.
            const auto code = !second_eye && rule.failure == kProtect ? "second_eye" : rule.code;
            return std::string(kPrefix) + std::string(code);
        }
        return {};
    }

    static constexpr std::string_view Parse(std::string_view line) {
        if (!line.starts_with(kPrefix)) return {};
        line.remove_prefix(kPrefix.size());
        if (line == "second_eye") return "second_eye";
        for (const auto& rule : kRules)
            if (rule.code == line) return rule.code;
        return {};
    }
};

}  // namespace core
