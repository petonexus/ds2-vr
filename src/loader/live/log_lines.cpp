#include <algorithm>
#include <charconv>
#include <fstream>

#include "loader/live/command.h"

namespace ds2vr {
namespace {

const Register log_lines("log", "[n] the last n lines of the log, 20 if not told", [](Live& live, const Words& words) {
    std::size_t wanted = 20;
    if (!words.empty()) std::from_chars(words[0].data(), words[0].data() + words[0].size(), wanted);
    std::ifstream file(live.host.log().path());
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) lines.push_back(line);
    std::string list;
    for (std::size_t i = lines.size() - std::min(wanted, lines.size()); i < lines.size(); ++i) {
        list += (list.empty() ? "" : ", ") + core::JsonText(lines[i]);
    }
    return core::Json().Add("ok", true).Raw("lines", "[" + list + "]").Text();
});

}  // namespace
}  // namespace ds2vr
