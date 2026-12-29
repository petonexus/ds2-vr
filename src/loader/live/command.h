// What tools can ask of the running game. A command is one Register in a .cpp of this folder: nothing else to edit.
#pragma once

#include <string>
#include <vector>

#include "core/json.h"
#include "loader/live/reload.h"

namespace ds2vr {

struct Live {
    Host& host;
    Reloader& reloader;
};

using Words = std::vector<std::string>;  // what followed the command's name

// Returns one line of JSON. "ok" says whether it worked, and "why" why not.
using Answer = std::string (*)(Live& live, const Words& words);

class Register {
public:
    Register(const char* name, const char* usage, Answer answer);

private:
    friend std::string Respond(Live& live, const std::string& request);
    friend std::string RespondAlone(Live& live, const std::string& request);
    const char* name_;
    const char* usage_;
    Answer answer_;
    const Register* next_;
};

// Words are separated by spaces; "double quotes" hold one with spaces, and \" a quote inside it.
Words Split(const std::string& request);

// The answer to one request: a command's, the running mod's, or the list of what can be asked.
std::string Respond(Live& live, const std::string& request);

// Only a command of the host's own, so it is safe from a thread of the mod while the host changes versions.
std::string RespondAlone(Live& live, const std::string& request);

inline std::string Refuse(const std::string& why) { return core::Json().Add("ok", false).Add("why", why).Text(); }

}  // namespace ds2vr
