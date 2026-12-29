#pragma once

namespace core {

enum class UiLanguage { English, Portuguese };

constexpr const char* UiText(UiLanguage language, const char* english, const char* portuguese) {
    return language == UiLanguage::Portuguese ? portuguese : english;
}

constexpr const char* LanguageCode(UiLanguage language) { return UiText(language, "en", "pt-BR"); }

}  // namespace core
