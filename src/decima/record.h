// Compound layout measured in build 1.10.89.0.
#pragma once
#include <cstddef>
#include <string>
#include <vector>
#include <cstdint>

namespace decima {

struct Attribute {
    const void* type;
    std::uint16_t offset, flags;
    std::uint32_t padding;
    const char* name;
    const void* accessors[4]{};
};
struct Record {
    std::uint32_t id;
    std::uint8_t kind, flags, bases, messages, order, marker;
    std::uint16_t count;
    std::uint32_t version, size, alignment;
    const void* functions[5];
    const char* name;
    const void* reserved[2];
    const void* parents;
    const Attribute* attributes;
    const void* tail[3]{};
};
static_assert(offsetof(Record, name) == 0x40 && offsetof(Record, attributes) == 0x60 && sizeof(Attribute) == 0x38);

struct TypeInfo {
    std::uintptr_t address = 0;
    std::uint32_t size = 0;
    std::vector<std::pair<std::string, unsigned>> fields;
    std::vector<std::uintptr_t> tables;
};

// Only the main image. A first virtual method returning the record ties it to its primary vtable.
TypeInfo DescribeType(const std::string& name);
std::vector<std::uintptr_t> Instances(const TypeInfo& type, std::uintptr_t begin, std::size_t bytes);
bool Camera(void* set, void* get, int enable, float seconds, bool& value, std::uintptr_t* service = nullptr);

// Cross-thread recheck of the same camera service already validated by its native getter on the game thread.
bool CameraFlagStillEnabled(std::uintptr_t service) noexcept;

}  // namespace decima
