// Reading a picture file with Windows Imaging: PNG, and anything else it decodes, as 8-bit RGB in one read.
#pragma once

#include <string>

#include "picture.h"

namespace judge {

// False with the reason in `why` when the file is missing, unreadable or not a picture.
bool LoadPicture(const std::wstring& path, Picture& picture, std::string& why);

// The text of a Windows path or message as UTF-8, for the answer.
std::string Narrow(const std::wstring& text);

}  // namespace judge
