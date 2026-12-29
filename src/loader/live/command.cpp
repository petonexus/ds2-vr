#include "loader/live/command.h"

namespace ds2vr {
namespace {

const Register* g_first = nullptr;  // filled while the DLL loads, by the static Registers of this folder

}  // namespace

Register::Register(const char* name, const char* usage, Answer answer)
    : name_(name), usage_(usage), answer_(answer), next_(g_first) {
    g_first = this;
}

Words Split(const std::string& request) {
    Words words;
    bool open = false, quoted = false;
    for (std::size_t i = 0; i < request.size(); ++i) {
        const char c = request[i];
        if (quoted && c == '\\' && i + 1 < request.size() && request[i + 1] == '"') {
            words.back() += request[++i];
        } else if (c == '"') {
            if (!open) words.emplace_back();
            open = true;
            quoted = !quoted;
        } else if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
            open = false;
        } else {
            if (!open) words.emplace_back();
            open = true;
            words.back() += c;
        }
    }
    return words;
}

std::string RespondAlone(Live& live, const std::string& request) {
    Words words = Split(request);
    for (const Register* command = g_first; command && !words.empty(); command = command->next_) {
        if (words.front() == command->name_) return command->answer_(live, {words.begin() + 1, words.end()});
    }
    return Refuse("the host has no such command");
}

std::string Respond(Live& live, const std::string& request) {
    Words words = Split(request);
    const std::string name = words.empty() ? "help" : words.front();
    if (!words.empty()) words.erase(words.begin());
    for (const Register* command = g_first; command; command = command->next_) {
        if (name == command->name_) return command->answer_(live, words);
    }
    std::string answer;
    if (live.host.Ask(request, answer)) return answer;
    // Only help and unknown commands need a formatted directory.
    core::Json known;
    for (const Register* command = g_first; command; command = command->next_) {
        known.Add(command->name_, command->usage_);
    }
    return core::Json().Add("ok", name == "help").Add("why", name == "help" ? "" : "no command " + name)
        .Raw("commands", known.Text()).Text();
}

}  // namespace ds2vr
