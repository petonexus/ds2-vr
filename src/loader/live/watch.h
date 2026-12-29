#pragma once
#include "loader/host.h"

namespace ds2vr {
std::string Watch(Host& host, std::uintptr_t address, std::size_t width, std::size_t ms, bool access);
}
