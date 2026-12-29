#include "core/checklist.h"

#include <utility>

#include "core/json.h"
#include "core/json_read.h"

namespace core {
namespace {

// Cut at `most` bytes, but not inside a letter: a byte that continues one is 10xxxxxx, so back up to where it began.
std::string Cut(const std::string& text, std::size_t most) {
    if (text.size() <= most) return text;
    auto end = most;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return text.substr(0, end);
}

// Whether the bytes are UTF-8 with no fault: no letter cut short, none written longer than it needs, none past Unicode, and
// no surrogates. Each limit below is on the second byte of the letters that begin with that byte.
bool IsUtf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : lead >= 0xC2 && lead <= 0xDF ? 2 : lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xF0 && lead <= 0xF4 ? 4 : 0;
        if (length == 0 || i + length > text.size()) return false;
        unsigned lowest = 0x80, highest = 0xBF;
        if (lead == 0xE0) lowest = 0xA0;
        if (lead == 0xED) highest = 0x9F;
        if (lead == 0xF0) lowest = 0x90;
        if (lead == 0xF4) highest = 0x8F;
        for (std::size_t k = 1; k < length; ++k) {
            const unsigned byte = static_cast<unsigned char>(text[i + k]);
            if (byte < (k == 1 ? lowest : 0x80) || byte > (k == 1 ? highest : 0xBF)) return false;
        }
        i += length;
    }
    return true;
}

// The texts of an item that may be missing, in the order they are written.
constexpr std::pair<const char*, std::string CheckItem::*> kMoreTexts[] = {
    {"text_pt_br", &CheckItem::portuguese},    {"do", &CheckItem::todo}, {"do_pt_br", &CheckItem::todo_portuguese}, {"see", &CheckItem::result},
    {"see_pt_br", &CheckItem::result_portuguese},
};

// Null and missing are no mark. Anything but "ok" and "not ok" has no meaning, and is not guessed at.
std::optional<Mark> ReadMark(const JsonValue* value) {
    if (!value || value->IsNull()) return Mark::None;
    if (value->IsString() && value->text == MarkName(Mark::Ok)) return Mark::Ok;
    if (value->IsString() && value->text == MarkName(Mark::NotOk)) return Mark::NotOk;
    return std::nullopt;
}

}  // namespace

std::string_view MarkName(Mark mark) {
    switch (mark) {
        case Mark::Ok: return "ok";
        case Mark::NotOk: return "not ok";
        case Mark::None: break;
    }
    return "";
}

std::optional<Checklist> ReadChecklist(std::string_view json, std::string& error) {
    // Text from another code page, or from UTF-16 that has a zero in every letter, is no list to read by guesswork.
    if (json.find('\0') != std::string_view::npos || !IsUtf8(json)) {
        error = "the file must be UTF-8 text";
        return std::nullopt;
    }
    const auto root = ReadJson(json, error);
    if (!root) return std::nullopt;
    const auto fail = [&](const std::string& why) {
        error = why;
        return std::optional<Checklist>{};
    };
    if (!root->IsObject()) return fail("the list must be an object");
    Checklist list;
    if (const auto* title = root->Find("title"); title && !title->IsNull()) {
        if (!title->IsString()) return fail("title must be text");
        list.title = Cut(title->text, kMaxCheckTextBytes);
    }
    if (const auto* title = root->Find("title_pt_br"); title && !title->IsNull()) {
        if (!title->IsString()) return fail("title_pt_br must be text");
        list.portuguese = Cut(title->text, kMaxCheckTextBytes);
    }
    const auto* items = root->Find("items");
    if (!items || !items->IsArray()) return fail("items must be a list");
    if (items->items.size() > kMaxCheckItems) return fail("a list may have 40 items at the most");
    for (const auto& entry : items->items) {
        const auto number = std::to_string(list.items.size() + 1);
        const auto where = "item " + number + ": ";
        if (!entry.IsObject()) return fail(where + "must be an object");
        const auto* text = entry.Find("text");
        if (!text || !text->IsString()) return fail(where + "text must be text");
        CheckItem item{number, Cut(text->text, kMaxCheckTextBytes), Mark::None};
        for (const auto& [key, field] : kMoreTexts) {
            const auto* more = entry.Find(key);
            if (!more || more->IsNull()) continue;
            if (!more->IsString()) return fail(where + std::string(key) + " must be text");
            item.*field = Cut(more->text, kMaxCheckTextBytes);
        }
        if (const auto* art = entry.Find("art"); art && !art->IsNull()) {
            if (!art->IsArray() || art->items.size() > kMaxCheckArt) return fail(where + "art must be a list of three names at the most");
            for (const auto& name : art->items) {
                if (!name.IsString()) return fail(where + "art must be a list of three names at the most");
                item.art.push_back(Cut(name.text, kMaxCheckIdBytes));
            }
        }
        if (const auto* id = entry.Find("id"); id && !id->IsNull()) {
            if (!id->IsString()) return fail(where + "id must be text");
            if (!id->text.empty()) item.id = Cut(id->text, kMaxCheckIdBytes);
        }
        for (const auto& before : list.items) {
            if (before.id == item.id) return fail(where + "the id \"" + item.id + "\" is used twice");
        }
        const auto mark = ReadMark(entry.Find("mark"));
        if (!mark) return fail(where + "mark must be null, \"ok\" or \"not ok\"");
        item.mark = *mark;
        list.items.push_back(std::move(item));
    }
    return list;
}

std::string WriteChecklist(const Checklist& list) {
    std::string out = "{\n  \"title\": " + JsonText(list.title);
    if (!list.portuguese.empty()) out += ",\n  \"title_pt_br\": " + JsonText(list.portuguese);
    out += ",\n  \"items\": [";
    for (std::size_t i = 0; i < list.items.size(); ++i) {
        const auto& item = list.items[i];
        const auto mark = item.mark == Mark::None ? std::string("null") : JsonText(MarkName(item.mark));
        auto row = Json().Add("id", item.id).Add("text", item.text).Raw("mark", mark);
        for (const auto& [key, field] : kMoreTexts)
            if (!(item.*field).empty()) row.Add(key, item.*field);
        if (!item.art.empty()) {
            std::string names;
            for (const auto& name : item.art) names += (names.empty() ? "" : ", ") + JsonText(name);
            row.Raw("art", "[" + names + "]");
        }
        out += (i ? ",\n    " : "\n    ") + row.Text();
    }
    return out + (list.items.empty() ? "]" : "\n  ]") + "\n}\n";
}

}  // namespace core
