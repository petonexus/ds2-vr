#include <charconv>

#include "loader/live/command.h"

namespace ds2vr {
namespace {

const Register get("get", "every value the mod lets you change", [](Live& live, const Words&) {
    core::Json values;
    for (const auto& [name, number] : live.host.Values()) values.Add(name, number);
    return core::Json().Add("ok", true).Raw("values", values.Text()).Text();
});

const Register set("set", "<name> <number> change a value now; it stays across versions", [](Live& live, const Words& words) {
    double number = 0;
    if (words.size() != 2) return Refuse("give a name and a number");
    const char* end = words[1].data() + words[1].size();
    const auto read = std::from_chars(words[1].data(), end, number);
    if (read.ec != std::errc() || read.ptr != end) return Refuse(words[1] + " is not a number");
    if (!live.host.SetValue(words[0], number)) return Refuse("no value " + words[0] + "; get lists them");
    return core::Json().Add("ok", true).Add(words[0], number).Text();
});

}  // namespace
}  // namespace ds2vr
