#include "core/json_read.h"

#include <charconv>
#include <cstdint>

namespace core {
namespace {

void AppendUtf8(std::string& out, std::uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

// Reads one value from the text, and remembers the first thing that was wrong with it.
class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    std::optional<JsonValue> Run(std::string& error) {
        if (text_.size() > kJsonMaxBytes) {
            error = "the text is too big";
            return std::nullopt;
        }
        if (text_.starts_with("\xEF\xBB\xBF")) at_ = begin_ = 3;
        JsonValue value;
        if (Value(value, 0)) {
            Space();
            if (at_ == text_.size()) {
                error.clear();
                return value;
            }
            Fail("unexpected text after the value");
        }
        error = Where() + why_;
        return std::nullopt;
    }

private:
    bool Fail(const char* why) {
        why_ = why;
        return false;
    }

    // "line 2, column 5: ", counted in bytes from 1.
    std::string Where() const {
        std::size_t line = 1, from = begin_;
        for (auto i = begin_; i < at_; ++i) {
            if (text_[i] == '\n') {
                ++line;
                from = i + 1;
            }
        }
        return "line " + std::to_string(line) + ", column " + std::to_string(at_ - from + 1) + ": ";
    }

    void Space() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\r' || text_[at_] == '\n')) ++at_;
    }
    bool Take(char c) {
        if (at_ >= text_.size() || text_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool Literal(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) return false;
        at_ += word.size();
        return true;
    }

    bool Value(JsonValue& out, int depth) {
        Space();
        if (at_ >= text_.size()) return Fail("a value is missing");
        const char c = text_[at_];
        if (c == '[') return Array(out, depth + 1);
        if (c == '{') return Object(out, depth + 1);
        if (c == '"') {
            out.kind = JsonValue::Kind::String;
            return String(out.text);
        }
        if (c == '-' || (c >= '0' && c <= '9')) return Number(out);
        if (const bool yes = Literal("true"); yes || Literal("false")) {
            out.kind = JsonValue::Kind::Bool;
            out.yes = yes;
            return true;
        }
        return Literal("null") || Fail("a value is missing");
    }

    bool Array(JsonValue& out, int depth) {
        if (depth > kJsonMaxDepth) return Fail("nested too deep");
        out.kind = JsonValue::Kind::Array;
        ++at_;
        Space();
        if (Take(']')) return true;
        do {
            if (!Value(out.items.emplace_back(), depth)) return false;
            Space();
        } while (Take(','));
        return Take(']') || Fail("expected , or ]");
    }

    bool Object(JsonValue& out, int depth) {
        if (depth > kJsonMaxDepth) return Fail("nested too deep");
        out.kind = JsonValue::Kind::Object;
        ++at_;
        Space();
        if (Take('}')) return true;
        do {
            Space();
            if (at_ >= text_.size() || text_[at_] != '"') return Fail("expected a key in quotes");
            auto& member = out.members.emplace_back();
            if (!String(member.first)) return false;
            Space();
            if (!Take(':')) return Fail("expected :");
            if (!Value(member.second, depth)) return false;
            Space();
        } while (Take(','));
        return Take('}') || Fail("expected , or }");
    }

    bool Digits() {
        const auto from = at_;
        while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') ++at_;
        return at_ > from;
    }

    bool Number(JsonValue& out) {
        const auto from = at_;
        Take('-');
        if (!Take('0') && !Digits()) return Fail("a number is missing");
        if (Take('.') && !Digits()) return Fail("digits are missing after the point");
        if (Take('e') || Take('E')) {
            if (!Take('+')) Take('-');
            if (!Digits()) return Fail("digits are missing in the exponent");
        }
        if (std::from_chars(text_.data() + from, text_.data() + at_, out.number).ec != std::errc{}) return Fail("the number is out of range");
        out.kind = JsonValue::Kind::Number;
        return true;
    }

    bool Hex4(std::uint32_t& code) {
        code = 0;
        for (int i = 0; i < 4; ++i, ++at_) {
            const char c = at_ < text_.size() ? text_[at_] : '\0';
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return Fail("four hex digits are missing");
            code = code * 16 + static_cast<std::uint32_t>(digit);
        }
        return true;
    }

    bool Escape(std::string& out) {
        switch (text_[at_++]) {
            case '"': out += '"'; return true;
            case '\\': out += '\\'; return true;
            case '/': out += '/'; return true;
            case 'b': out += '\b'; return true;
            case 'f': out += '\f'; return true;
            case 'n': out += '\n'; return true;
            case 'r': out += '\r'; return true;
            case 't': out += '\t'; return true;
            case 'u': break;
            default: --at_; return Fail("unknown escape");
        }
        std::uint32_t code = 0, low = 0;
        if (!Hex4(code)) return false;
        if (code >= 0xDC00 && code <= 0xDFFF) return Fail("a low surrogate may not come first");
        if (code >= 0xD800 && code <= 0xDBFF) {  // two of them make one letter
            if (!(Take('\\') && Take('u') && Hex4(low)) || low < 0xDC00 || low > 0xDFFF) return Fail("a high surrogate needs a low one after it");
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        AppendUtf8(out, code);
        return true;
    }

    bool String(std::string& out) {
        ++at_;
        while (at_ < text_.size()) {
            const auto c = static_cast<unsigned char>(text_[at_]);
            if (c == '"') {
                ++at_;
                return true;
            }
            if (c < 0x20) return Fail("text may not hold a line break or control character");
            ++at_;
            if (c != '\\') out += static_cast<char>(c);
            else if (at_ >= text_.size()) break;
            else if (!Escape(out)) return false;
        }
        return Fail("text does not end");
    }

    std::string_view text_;
    std::size_t at_ = 0, begin_ = 0;
    const char* why_ = "";
};

}  // namespace

const JsonValue* JsonValue::Find(std::string_view key) const {
    for (const auto& [name, value] : members) {
        if (name == key) return &value;
    }
    return nullptr;
}

std::optional<JsonValue> ReadJson(std::string_view text, std::string& error) { return Reader(text).Run(error); }

}  // namespace core
