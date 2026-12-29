// The list of what to check in the headset: how it is read, how the marks are written back, and what it refuses.
#include "core/checklist.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "checklist: %s\n", what);
    std::exit(1);
}

using core::Mark;

std::optional<core::Checklist> Read(std::string_view json, std::string* why = nullptr) {
    std::string error = "left over";
    auto list = core::ReadChecklist(json, error);
    Check(list.has_value() == error.empty(), "an error is told exactly when there is no list");
    if (why) *why = error;
    return list;
}

// For text that must be read: it stops the test, with the reason, rather than look into nothing.
core::Checklist Must(std::string_view json) {
    std::string why;
    auto list = Read(json, &why);
    if (!list) {
        std::fprintf(stderr, "checklist: %.60s: %s\n", std::string(json).c_str(), why.c_str());
        std::exit(1);
    }
    return *list;
}

// One item of text, and the list that holds it.
std::string Item(const std::string& text, const std::string& id = "a") { return R"({"id": ")" + id + R"(", "text": ")" + text + R"(", "mark": null})"; }
std::string List(const std::string& items) { return R"({"title": "t", "items": [)" + items + "]}"; }

void Names() {
    Check(core::MarkName(Mark::None).empty() && core::MarkName(Mark::Ok) == "ok" && core::MarkName(Mark::NotOk) == "not ok", "the three marks have their words");
}

void Reading() {
    const auto list = Read(R"({
        "title": "Headset test, 18 December",
        "items": [
            {"id": "walk", "text": "Walk where the headset looks", "mark": null},
            {"id": "grip", "text": "Take the box", "mark": "ok"},
            {"id": "ear", "text": "D-pad at the ear", "mark": "not ok"}
        ]})");
    Check(list && list->title == "Headset test, 18 December" && list->items.size() == 3, "a list as the file is written");
    Check(list->items[0].id == "walk" && list->items[0].text == "Walk where the headset looks" && list->items[0].mark == Mark::None, "an item that is not marked");
    Check(list->items[1].mark == Mark::Ok && list->items[2].mark == Mark::NotOk && list->items[2].id == "ear", "and the marks");

    const auto bare = Read(R"({"items": [{"text": "one"}, {"id": "", "text": "two", "mark": null}, {"id": "x", "text": "three"}, {"text": "four"}]})");
    Check(bare && bare->title.empty(), "a title that is missing is empty");
    Check(bare->items[0].id == "1" && bare->items[1].id == "2" && bare->items[2].id == "x" && bare->items[3].id == "4", "an item without an id has its number");
    Check(bare->items[0].mark == Mark::None && bare->items[2].mark == Mark::None, "and one without a mark has none");
    Check(Must(R"({"title": "t", "items": []})").items.empty(), "a list may have no items");
    const auto nulls = Read(R"({"title": null, "items": [{"id": null, "text": "five"}]})");
    Check(nulls && nulls->title.empty() && nulls->items[0].id == "1", "null is as good as missing for a title and an id");

    const auto more = Read(R"({"version": 3, "notes": [1, 2], "title": "t", "items": [{"id": "a", "text": "b", "extra": {"x": 1}, "mark": "ok"}]})");
    Check(more && more->items.size() == 1 && more->items[0].mark == Mark::Ok, "keys that are not known are ignored");
    Check(Must("\xEF\xBB\xBF" + List(Item("x"))).items.size() == 1, "a file from a Windows tool, with its byte order mark");
}

void Refusing() {
    std::string why;
    for (const char* json : {"", "nonsense", "[]", "\"list\"", "{}", R"({"title": "t"})", R"({"items": {}})", R"({"items": "x"})", R"({"items": [1]})",
                             R"({"items": [[]]})", R"({"items": [{"id": "a"}]})", R"({"items": [{"text": 5}]})", R"({"items": [{"text": null}]})",
                             R"({"title": 5, "items": []})", R"({"items": [{"id": 7, "text": "x"}]})", R"({"items": [{"id": true, "text": "x"}]})",
                             R"({"items": [{"text": "x", "mark": "maybe"}]})",
                             R"({"items": [{"text": "x", "mark": "OK"}]})", R"({"items": [{"text": "x", "mark": ""}]})",
                             R"({"items": [{"text": "x", "mark": 1}]})", R"({"items": [{"text": "x", "mark": true}]})",
                             R"({"items": [{"text": "x", "mark": ["ok"]}]})", R"({"items": [{"text": "x"}] x)"})
        Check(!Read(json), json);
    Check(!Read(R"({"items": [{"text": "x"}, {"text": "y", "mark": "later"}]})", &why) && why.find("item 2") != std::string::npos && why.find("mark") != std::string::npos,
          "the error names the item and what is wrong with it");
    Check(!Read(R"({"items": [{"text": "x"}, {"id": "b"}]})", &why) && why.find("item 2") != std::string::npos && why.find("text") != std::string::npos, "also for a text");
    Check(!Read(R"({"items": [{"text": "x"}, 7]})", &why) && why.find("item 2") != std::string::npos && why.find("object") != std::string::npos,
          "an item that is no object is told so");
    Check(!Read("{\n  \"items\": [,]}", &why) && why.find("line 2") != std::string::npos, "and the reader's error says where in the file");

    std::string items;
    for (std::size_t i = 0; i < core::kMaxCheckItems; ++i) items += (i ? "," : "") + Item("x", std::to_string(i));
    Check(Must(List(items)).items.size() == 40, "40 items are the most");
    Check(!Read(List(items + "," + Item("x", "more")), &why) && why.find("40") != std::string::npos, "one more is an error, not a list quietly cut short");
}

void Cutting() {
    const auto text = [](const std::string& value) { return Must(List(Item(value))).items[0].text; };
    const std::string accent = "\xC3\xA9", euro = "\xE2\x82\xAC", face = "\xF0\x9F\x98\x80";
    Check(text(std::string(200, 'a')) == std::string(200, 'a'), "200 bytes stay");
    Check(text(std::string(201, 'a')) == std::string(200, 'a') && text(std::string(5000, 'a')).size() == 200, "more are cut at 200");
    Check(text(std::string(198, 'a') + accent) == std::string(198, 'a') + accent, "a letter that ends at 200 stays");
    Check(text(std::string(199, 'a') + accent) == std::string(199, 'a'), "one of two bytes that would be cut in the middle goes whole");
    Check(text(std::string(198, 'a') + euro) == std::string(198, 'a'), "and one of three");
    Check(text(std::string(197, 'a') + face) == std::string(197, 'a'), "and one of four");
    Check(text(std::string(199, 'a') + face + "b") == std::string(199, 'a'), "wherever the cut falls in it");
    std::string accents;
    for (int i = 0; i < 101; ++i) accents += accent;
    Check(text(accents).size() == 200 && text(accents).back() == accent.back(), "a line of letters of two bytes is cut after the hundredth");
    const auto title = [](const std::string& value) { return Must(R"({"title": ")" + value + R"(", "items": []})").title; };
    Check(title(std::string(200, 'a')) == std::string(200, 'a') && title(std::string(500, 'a')) == std::string(200, 'a'), "a title is cut at 200 as well");
    Check(title(std::string(199, 'a') + accent) == std::string(199, 'a') && title(std::string(198, 'a') + accent) == std::string(198, 'a') + accent,
          "where a letter ends");
    const auto id = [](const std::string& value) { return Must(List(Item("x", value))).items[0].id; };
    Check(id(std::string(64, 'a')) == std::string(64, 'a') && id(std::string(300, 'a')) == std::string(64, 'a'), "an id is cut at 64");
    Check(id(std::string(63, 'a') + accent) == std::string(63, 'a') && id(std::string(62, 'a') + accent) == std::string(62, 'a') + accent,
          "where a letter ends");
}

void Utf8() {
    std::string why;
    const auto holding = [](const std::string& bytes) { return R"({"title": ")" + bytes + R"(", "items": [{"text": "x"}]})"; };
    for (const char* good : {"plain", "caf\xC3\xA9", "\xC2\x80", "\xDF\xBF", "\xE0\xA0\x80", "\xE2\x82\xAC", "\xED\x9F\xBF", "\xEF\xBF\xBF", "\xF0\x90\x80\x80",
                             "\xF0\x9F\x98\x80", "\xF4\x8F\xBF\xBF"})
        Check(Read(holding(good)).has_value(), good);
    for (const char* bad : {"caf\xE9", "\x80", "\xBF", "\xC3", "\xC3(", "\xC0\x80", "\xC1\xBF", "\xE0\x80\x80", "\xE2\x82", "\xE2(\xAC", "\xED\xA0\x80", "\xF0\x80\x80\x80",
                            "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xF8\x88\x80\x80\x80", "\xFE", "\xFF"})
        Check(!Read(holding(bad), &why) && why.find("UTF-8") != std::string::npos, bad);
    Check(!Read(R"({"unknown": "caf)" + std::string("\xE9") + R"(", "title": "t", "items": []})", &why) && why.find("UTF-8") != std::string::npos,
          "bytes that are not UTF-8 are a fault wherever they are in the file");

    // A file saved by a Windows editor as UTF-16, with or without its mark, or the other way round.
    const std::string plain = R"({"title": "t", "items": [{"text": "x"}]})";
    std::string little = "\xFF\xFE", big = "\xFE\xFF", unmarked;
    for (const char c : plain) {
        little += std::string{c, '\0'};
        big += std::string{'\0', c};
        unmarked += std::string{c, '\0'};
    }
    for (const auto* text : {&little, &big, &unmarked}) Check(!Read(*text, &why) && why == "the file must be UTF-8 text", "UTF-16 is told plainly");

    // A letter that the end of the file cuts short, in a buffer of exactly that size: reading past it is found by the sanitizer.
    for (const char* tail : {"\xC3", "\xE2\x82", "\xF0\x9F\x98"}) {
        const std::string cut = plain + tail;
        const std::unique_ptr<char[]> exact(new char[cut.size()]);
        std::copy(cut.begin(), cut.end(), exact.get());
        Check(!Read(std::string_view(exact.get(), cut.size()), &why) && why.find("UTF-8") != std::string::npos, "a letter cut short by the end of the file");
    }
}

void Twice() {
    std::string why;
    const auto two = [](const std::string& first, const std::string& second) { return "{\"items\": [" + first + "," + second + "]}"; };
    Check(!Read(two(Item("x", "a"), Item("y", "a")), &why) && why.find("item 2") != std::string::npos && why.find("\"a\"") != std::string::npos && why.find("twice") != std::string::npos,
          "an id twice is an error, at the second");
    Check(!Read(two(R"({"id": "2", "text": "x"})", R"({"text": "y"})"), &why) && why.find("item 2") != std::string::npos, "an item numbered like the id of one before");
    Check(!Read(two(R"({"text": "x"})", R"({"id": "1", "text": "y"})"), &why) && why.find("item 2") != std::string::npos, "or like the number of one before");
    Check(Read(two(Item("x", "a"), Item("y", "A"))).has_value() && Read(two(Item("x", "a"), Item("y", "b"))).has_value(), "ids that differ are well");
    const std::string same(64, 'a');
    Check(!Read(two(Item("x", same + "x"), Item("y", same + "y")), &why) && why.find("twice") != std::string::npos, "ids that are the same once they are cut");
}

void Writing() {
    const core::Checklist list{"Headset test, \"18\" December",
                               {{"walk", "Walk where the headset looks", Mark::None}, {"grip", "Take the \"box\"", Mark::NotOk}, {"ear", "D-pad", Mark::Ok}}};
    Check(core::WriteChecklist(list) ==
              "{\n  \"title\": \"Headset test, \\\"18\\\" December\",\n  \"items\": [\n"
              "    {\"id\": \"walk\", \"text\": \"Walk where the headset looks\", \"mark\": null},\n"
              "    {\"id\": \"grip\", \"text\": \"Take the \\\"box\\\"\", \"mark\": \"not ok\"},\n"
              "    {\"id\": \"ear\", \"text\": \"D-pad\", \"mark\": \"ok\"}\n  ]\n}\n",
          "one item to a line");
    Check(core::WriteChecklist({"Empty", {}}) == "{\n  \"title\": \"Empty\",\n  \"items\": []\n}\n", "a list with nothing in it");

    Check(Read(core::WriteChecklist(list)) == list, "what is written is read back");
    const core::Checklist odd{"\xC3\xA9 \\ \t\n \"q\" \xF0\x9F\x98\x80 \x01", {{"i\"d", "line one\nline \\two\\\t\xE2\x82\xAC", Mark::Ok}, {"n", "", Mark::NotOk}}};
    Check(Read(core::WriteChecklist(odd)) == odd, "also with quotes, backslashes, line breaks, control characters and UTF-8");
    core::Checklist full{"full", {}};
    for (std::size_t i = 0; i < core::kMaxCheckItems; ++i) full.items.push_back({std::to_string(i + 1), "item " + std::to_string(i), static_cast<Mark>(i % 3)});
    Check(Read(core::WriteChecklist(full)) == full, "forty items with every mark");

    auto marked = Must(core::WriteChecklist(full));
    marked.items[7].mark = Mark::NotOk;
    Check(Read(core::WriteChecklist(marked)) == marked && !(marked == full), "a mark that the player changes is kept");
}

void Explaining() {
    const auto list = Must(R"({"items": [{"id": "map", "text": "The map", "do": "Close both grips", "do_pt_br": "Feche os dois grips", "see": "It grows",
                                "see_pt_br": "Ele cresce", "art": ["MapBoth", "LeftGrip"], "mark": "ok"}, {"text": "Old", "do": null, "art": null}]})");
    const auto& item = list.items[0];
    using enum core::UiLanguage;
    Check(item.Todo(English) == "Close both grips" && item.Todo(Portuguese) == "Feche os dois grips", "what to do, in both languages");
    Check(item.Result(English) == "It grows" && item.Result(Portuguese) == "Ele cresce", "and what should come of it");
    Check(item.art == std::vector<std::string>{"MapBoth", "LeftGrip"}, "with its drawings in their order");
    Check(list.items[1].todo.empty() && list.items[1].result.empty() && list.items[1].art.empty(), "an item without them has none");
    Check(Read(core::WriteChecklist(list)) == list, "a mark in the headset loses none of it");
    Check(Must(List(R"({"text": "x", "do": ")" + std::string(201, 'a') + R"("})")).items[0].todo.size() == 200, "they are cut as a text is");
    for (const auto* bad : {R"({"text": "x", "do": 1})", R"({"text": "x", "see": ["a"]})", R"({"text": "x", "art": "MapBoth"})", R"({"text": "x", "art": [1]})",
                            R"({"text": "x", "art": ["a", "b", "c", "d"]})"}) {
        std::string why;
        Check(!Read(List(bad), &why) && why.find("item 1") != std::string::npos, bad);
    }
}

}  // namespace

int main() {
    Names();
    Reading();
    Refusing();
    Cutting();
    Utf8();
    Twice();
    Writing();
    Explaining();
}
