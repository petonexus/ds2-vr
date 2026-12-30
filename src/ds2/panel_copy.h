#pragma once

#include <span>
#include <string>
#include <vector>

#include "core/controls.h"
#include "core/fit.h"
#include "core/ideas.h"
#include "ds2/picture_form.h"

namespace ds2 {

struct FitCopy { std::string_view label, hint; };
FitCopy FitWords(core::FitKey key, core::UiLanguage language);
void LadderWords(const core::Fit& fit, std::string& value, std::string& hint);
void SettingControls(const core::Fit& fit, core::FitKey key, std::string& label, std::string& hint);
std::vector<core::ControlRow> GuideWords(core::UiLanguage language, core::MenuButton binding = core::MenuButton::LeftMenu);
FitCopy FormWords(PictureForm form, core::UiLanguage language);
constexpr const char* EyeBuildWarning(core::UiLanguage language) {
    return core::UiText(language, "One Eye failed. 2 views raise GPU load.", "One Eye falhou. 2 vistas exigem mais da GPU.");
}
std::string RenderSize(const PictureNow& now, core::UiLanguage language);
FitCopy IdeaWords(core::Idea idea, core::UiLanguage language);
core::ControlRow ControlWords(const core::ControlRow& row, core::UiLanguage language, core::MenuButton binding = core::MenuButton::LeftMenu);
std::span<const std::string_view> ControlPictures(std::string_view control, core::MenuButton binding);

// Synthesized text owns its button names. Both the headset and the Player use the saved layout.
struct ControlEntry {
    std::string control, world, menu;
    std::vector<std::string_view> pictures{};
    bool wheel = false;
};
ControlEntry ControllerEntry(const core::ControlRow& original, const core::Fit& fit);
std::vector<ControlEntry> PlayerGuide(const core::Fit& fit);

}  // namespace ds2
