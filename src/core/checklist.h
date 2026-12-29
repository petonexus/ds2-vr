// What one opening of the game in the headset is for: a list written by whoever prepares the run, and marked by the
// player while it goes.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ui_language.h"

namespace core {

enum class Mark { None, Ok, NotOk };
std::string_view MarkName(Mark mark);  // "", "ok", "not ok"

struct CheckItem {
    std::string id, text;
    Mark mark = Mark::None;
    std::string portuguese{};
    // What to press or to do, and what should come of it. With them `text` is the name of the thing that is tested.
    std::string todo{}, todo_portuguese{}, result{}, result_portuguese{};
    std::vector<std::string> art{};  // the names of its drawings (core/gesture_art.h), in the order of the steps
    const std::string& Text(UiLanguage language) const { return Pick(text, portuguese, language); }
    const std::string& Todo(UiLanguage language) const { return Pick(todo, todo_portuguese, language); }
    const std::string& Result(UiLanguage language) const { return Pick(result, result_portuguese, language); }
    bool operator==(const CheckItem&) const = default;

private:
    static const std::string& Pick(const std::string& english, const std::string& portuguese, UiLanguage language) {
        return language == UiLanguage::Portuguese && !portuguese.empty() ? portuguese : english;
    }
};

struct Checklist {
    std::string title;
    std::vector<CheckItem> items;
    std::string portuguese{};
    const std::string& Title(UiLanguage language) const {
        return language == UiLanguage::Portuguese && !portuguese.empty() ? portuguese : title;
    }
    bool operator==(const Checklist&) const = default;
};

inline constexpr std::size_t kMaxCheckItems = 40, kMaxCheckTextBytes = 200, kMaxCheckIdBytes = 64, kMaxCheckArt = 3;

// {"title": "...", "items": [{"id": "walk", "text": "...", "mark": null}, ...]}. A mark is null, "ok" or "not ok". An item
// without an id gets its number, counted from 1. A title or text over 200 bytes, and an id over 64, are cut where a letter
// ends. Optional title_pt_br and text_pt_br translate the same items and marks. Keys that are not known are ignored.
// An item may also say what to do ("do"), what should happen ("see"), both with a _pt_br of their own, and name up to three
// drawings ("art": ["BackList", "RightGrip"]). A name that is no drawing is kept, and nothing is drawn for it.
// A list is an error when it is not of this shape, has more than 40 items, uses
// an id twice (after the numbers are given), or is not UTF-8.
std::optional<Checklist> ReadChecklist(std::string_view json, std::string& error);

// The same shape, one item to a line. ReadChecklist gives back what it was given.
std::string WriteChecklist(const Checklist& list);

}  // namespace core
