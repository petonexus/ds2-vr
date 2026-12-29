// judge pair|same ...: pictures of both eyes in, one line of JSON out. See command.h for the words and exit codes.
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "command.h"

int wmain(int argc, wchar_t** argv) {
    const std::vector<std::wstring> args(argv + 1, argv + argc);
    std::string line;
    const int code = judge::Run(args, line);
    std::printf("%s\n", line.c_str());
    return code;
}
