// The command line of judge.exe, as a function: arguments in, the answer line and the exit code out.
#pragma once

#include <string>
#include <vector>

namespace judge {

// `args` are the words after the program name. The line has no newline. The exit code is 0 for passed, 1 for failed
// and 2 for could not tell, which is also what an unreadable picture or a bad command line gets.
int Run(const std::vector<std::wstring>& args, std::string& line);

}  // namespace judge
