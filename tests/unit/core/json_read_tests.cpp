// The reader of JSON files: what it takes, what it refuses, and where it says the fault is.
#include "core/json_read.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "json read: %s\n", what);
    std::exit(1);
}

std::optional<core::JsonValue> Read(std::string_view text, std::string* why = nullptr) {
    std::string error = "left over";
    auto value = core::ReadJson(text, error);
    Check(value.has_value() == error.empty(), "an error is told exactly when there is no value");
    if (why) *why = error;
    return value;
}

// For text that must be read: it stops the test, with the reason, rather than look into nothing.
core::JsonValue Must(std::string_view text) {
    std::string why;
    auto value = Read(text, &why);
    if (!value) {
        std::fprintf(stderr, "json read: %.60s: %s\n", std::string(text).c_str(), why.c_str());
        std::exit(1);
    }
    return *value;
}

bool Refuses(std::string_view text) { return !Read(text); }

// The escape of a letter by its code, such as U("00e9"). Put together here, so that no tool turns it into the letter.
std::string U(const char* hex) { return std::string(1, '\\') + 'u' + hex; }
std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

void Scalars() {
    Check(Must("null").IsNull() && Must(" \t\r\n null \n").IsNull(), "null, in any white space");
    Check(Must("true").IsBool() && Must("true").yes && !Must("false").yes && Must("false").IsBool(), "true and false");
    Check(Must("12").number == 12 && Must("-3.5").number == -3.5 && Must("0").number == 0, "whole and broken numbers");
    Check(Must("1e3").number == 1000 && Must("2E-2").number == 0.02 && Must("-0.25e+1").number == -2.5, "numbers with an exponent");
    Check(Must("\"a b\"").IsString() && Must("\"a b\"").text == "a b" && Must("\"\"").text.empty(), "text");
    Check(Must("\"d\xC3\xA9j\xC3\xA0 \xE2\x82\xAC\"").text == "d\xC3\xA9j\xC3\xA0 \xE2\x82\xAC", "UTF-8 goes through as it is");
    Check(!Must("5").IsString() && !Must("\"5\"").IsNumber() && !Must("null").IsBool(), "each kind is only its own");
}

void Escapes() {
    Check(Must(R"("\" \\ \/ \b \f \n \r \t")").text == "\" \\ / \b \f \n \r \t", "the short escapes");
    Check(Must(Quoted(U("0041") + U("00e9") + U("00E9"))).text == "A\xC3\xA9\xC3\xA9", "a code gives UTF-8, in either case of letters");
    Check(Must(Quoted(U("20ac"))).text == "\xE2\x82\xAC", "three bytes of it");
    Check(Must(Quoted(U("d83d") + U("de00"))).text == "\xF0\x9F\x98\x80", "a pair of surrogates is one letter of four bytes");
    Check(Must(Quoted("a" + U("0000") + "b")).text == std::string("a\0b", 3), "a zero is kept");
    Check(Refuses(Quoted(U("d83d"))) && Refuses(Quoted(U("d83d") + "x")) && Refuses(Quoted(U("d83d") + U("0041"))), "a high surrogate alone");
    Check(Refuses(Quoted(U("de00"))) && Refuses(Quoted(U("de00") + U("d83d"))), "a low surrogate alone or first");
    Check(Refuses(Quoted(U("12"))) && Refuses(Quoted(U("12g4"))) && Refuses(R"("\x41")") && Refuses(R"("\)"), "a broken escape");
    Check(Refuses("\"a\nb\"") && Refuses("\"a\tb\"") && Refuses(std::string("\"a\x01\"")), "a raw control character in text");
    Check(Refuses("\"open") && Refuses("\"open\\\""), "text that does not end");
}

void Structure() {
    const auto list = Must(" [1, \"two\" ,[3], {}, null] ");
    Check(list.IsArray() && list.items.size() == 5 && list.items[1].text == "two" && list.items[2].items[0].number == 3 && list.items[3].IsObject() &&
              list.items[4].IsNull(),
          "an array of anything");
    Check(Must("[]").items.empty() && Must("{}").members.empty(), "empty ones");

    const auto thing = Must(R"({"b": 1, "a": {"x": [true]}, "b": 2, "c": "z"})");
    Check(thing.IsObject() && thing.members.size() == 4, "an object keeps every member");
    Check(thing.members[0].first == "b" && thing.members[1].first == "a" && thing.members[3].first == "c", "in the order of the file");
    Check(thing.Find("b") && thing.Find("b")->number == 1, "Find gives the first of the same key");
    Check(thing.Find("a")->Find("x")->items[0].yes && thing.Find("c")->text == "z", "and goes inside");
    Check(!thing.Find("d") && !thing.Find("") && !Must("[1]").Find("a") && !Must("\"a\"").Find("a"), "nothing for what is not there");
    Check(Must("{\"" + U("0061") + "\": 1}").Find("a") != nullptr, "a key may be written with an escape");
}

void Refusals() {
    for (const char* text : {"", "   ", "x", "tru", "nulll", "'a'", "[1,]", "[,1]", "[1 2]", "[1", "]", "{\"a\": 1,}", "{\"a\" 1}", "{a: 1}",
                             "{\"a\": }", "{\"a\": 1", "{1: 2}", "01", "1.", ".5", "+1", "-", "1e", "1e+", "--1", "0x10", "NaN", "Infinity",
                             "1e999", "-1e999"})
        Check(Refuses(text), text);
    Check(Refuses("1 2") && Refuses("{} x") && Refuses("[]]") && Refuses("null,") && Refuses("\"a\"\"b\""), "nothing may follow the value");
    Check(Read("{} \n\t ").has_value() && Read("[1]\r\n").has_value(), "except white space");
    Check(Must("\xEF\xBB\xBF{\"a\": 1}").Find("a") && Refuses("\xEF\xBB\xBF") && Refuses("{}\xEF\xBB\xBF"), "a byte order mark first is let by");
}

void Limits() {
    const auto nested = [](int depth, bool arrays) {
        std::string text;
        for (int i = 0; i < depth; ++i) text += arrays ? "[" : "{\"a\": ";
        text += "1";
        for (int i = 0; i < depth; ++i) text += arrays ? "]" : "}";
        return text;
    };
    Check(Read(nested(core::kJsonMaxDepth, true)).has_value() && Read(nested(core::kJsonMaxDepth, false)).has_value(), "32 arrays or objects inside each other");
    std::string why;
    Check(!Read(nested(core::kJsonMaxDepth + 1, true), &why) && why.find("deep") != std::string::npos, "not 33 arrays");
    Check(Refuses(nested(core::kJsonMaxDepth + 1, false)), "nor 33 objects");
    Check(Refuses(std::string(100000, '[')), "nor a hundred thousand, which must not overflow the stack");

    const auto text = [](std::size_t bytes) { return "\"" + std::string(bytes - 2, 'a') + "\""; };
    Check(Read(text(core::kJsonMaxBytes)).has_value(), "1 MiB is the most");
    Check(!Read(text(core::kJsonMaxBytes + 1), &why) && why.find("big") != std::string::npos, "one byte more is too big");
}

void Where() {
    std::string why;
    Check(!Read("{\n  x}", &why) && why.find("line 2, column 3") != std::string::npos, "the error says the line and the column");
    Check(!Read("[1, 2, \n\n 3 4]", &why) && why.find("line 3, column 4") != std::string::npos, "after blank lines too");
    Check(!Read("{} {}", &why) && why.find("line 1, column 4") != std::string::npos, "the garbage after the value is found where it begins");
}

}  // namespace

int main() {
    Scalars();
    Escapes();
    Structure();
    Refusals();
    Limits();
    Where();
}
