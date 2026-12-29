#include "decima/record.h"

#include <windows.h>
#include <algorithm>
#include <cstring>

namespace decima {
namespace {

using Ptr = std::uintptr_t;
struct Block {
    Ptr address = 0;
    std::size_t size = 0;
    bool Contains(Ptr p, std::size_t bytes) const {
        return bytes <= size && p - address <= size - bytes;
    }
    // The search covers padding between global variables too, including ASan's red zones. Only examine mapped bytes.
    template <class T>
    __declspec(no_sanitize_address) T At(Ptr p) const {
        T result{};
        if (Contains(p, sizeof(T))) {
            auto* out = reinterpret_cast<unsigned char*>(&result);
            for (std::size_t i = 0; i < sizeof(T); ++i) out[i] = *reinterpret_cast<const volatile unsigned char*>(p + i);
        }
        return result;
    }
};

struct Image {
    Block data, constants, code;
    const Ptr base = reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
    Image() {
        const auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        auto* section = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            const Block part{base + section->VirtualAddress, section->Misc.VirtualSize};
            if (std::memcmp(section->Name, ".data", 6) == 0) data = part;
            if (std::memcmp(section->Name, ".rdata", 7) == 0) constants = part;
            if (std::memcmp(section->Name, ".text", 6) == 0) code = part;
        }
    }
    std::string Name(const char* p) const {
        const Ptr at = reinterpret_cast<Ptr>(p);
        const Block& part = data.Contains(at, 1) ? data : constants;
        std::string value;
        for (unsigned i = 0; i < 160 && part.Contains(at + i, 1); ++i) {
            char c = part.At<char>(at + i);
            if (!c) return value;
            if (c < ' ' || c > '~') break;
            value += c;
        }
        return {};
    }
    bool Returns(Ptr method, Ptr record) const {
        if (code.At<unsigned char>(method) == 0xe9) method += 5 + code.At<int>(method + 1);  // linker thunk
        // lea rax,[rip+record]; ret
        return (code.At<unsigned>(method) & 0xffffff) == 0x058d48 && code.At<unsigned char>(method + 7) == 0xc3 &&
               method + 7 + code.At<int>(method + 3) == record;
    }
};
}  // namespace

TypeInfo DescribeType(const std::string& name) {
    if (name.empty()) return {};
    Image image;
    const Block data = image.data, r = image.constants;
    TypeInfo result;
    for (Ptr p = data.address; data.Contains(p, sizeof(Record)); p += sizeof(Ptr)) {
        if (data.At<unsigned char>(p + 4) != 4 || data.At<unsigned char>(p + 9) != 255) continue;
        const auto record = data.At<Record>(p);
        if (!record.size || image.Name(record.name) != name) continue;
        if (result.address) return {};  // ambiguous
        result.address = p;
        result.size = record.size;
        const Ptr fields = reinterpret_cast<Ptr>(record.attributes);
        for (unsigned i = 0; i < record.count; ++i) {
            const auto at = fields + i * sizeof(Attribute);
            const Attribute field = (data.Contains(at, sizeof(Attribute)) ? data : r).At<Attribute>(at);
            if (!field.type || field.offset >= record.size) continue;
            auto label = image.Name(field.name);
            if (!label.empty()) result.fields.emplace_back(label, field.offset);
        }
    }
    if (!result.address) return {};
    for (Ptr p = r.address + sizeof(Ptr); r.Contains(p, sizeof(Ptr)); p += sizeof(Ptr)) {
        const Ptr locator = r.At<Ptr>(p - sizeof(Ptr));
        if (!r.Contains(locator, 24) || r.At<unsigned>(locator) != 1 || r.At<unsigned>(locator + 4) != 0 ||
            image.base + r.At<unsigned>(locator + 20) != locator) continue;
        if (image.Returns(r.At<Ptr>(p), result.address)) result.tables.push_back(p);
    }
    return result;
}

std::vector<Ptr> Instances(const TypeInfo& type, Ptr begin, std::size_t bytes) {
    std::vector<Ptr> found;
    if (type.tables.empty() || type.size < sizeof(Ptr)) return found;
    const auto scan = [&](Block block) {
        for (Ptr p = block.address; block.Contains(p, type.size) && found.size() < 64; p += sizeof(Ptr)) {
            const auto table = block.At<Ptr>(p);
            if (std::find(type.tables.begin(), type.tables.end(), table) != type.tables.end()) found.push_back(p);
        }
    };
    if (!begin) scan(Image{}.data);
    else {
        // Take a snapshot of one explicitly selected region. A disappearing allocation cannot fault the reader.
        std::vector<unsigned char> copy(bytes);
        if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(begin), copy.data(), bytes, nullptr)) {
            const auto base = reinterpret_cast<Ptr>(copy.data());
            scan({base, bytes});
            for (auto& address : found) address = address - base + begin;
        }
    }
    return found;
}

// Only the validated camera pair in the hook map. Neither implementation checks that its service is ready.
bool Camera(void* set, void* get, int enable, float seconds, bool& value, std::uintptr_t* service) {
    if (!set || !get) return false;
    const auto base = reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
    if (reinterpret_cast<Ptr>(set) - base != 0xB5CC60 || reinterpret_cast<Ptr>(get) - base != 0xE22470) return false;
    const auto current = *reinterpret_cast<const Ptr*>(base + 0x623EA08);
    if (!current || (service && *service && *service != current)) return false;
    if (enable >= 0) reinterpret_cast<void (*)(void*, bool, float)>(set)(nullptr, enable != 0, seconds);
    reinterpret_cast<void (*)(bool*)>(get)(&value);
    if (service) {
        if (*reinterpret_cast<const Ptr*>(base + 0x623EA08) != current) return false;
        *service = current;
    }
    return true;
}

bool CameraFlagStillEnabled(std::uintptr_t service) noexcept {
    const auto base = reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
    const auto* slot = reinterpret_cast<const void*>(base + 0x623EA08);
    const HANDLE process = GetCurrentProcess();
    Ptr current = 0;
    std::uint8_t flag = 0;
    return service && ReadProcessMemory(process, slot, &current, sizeof current, nullptr) && current == service &&
           ReadProcessMemory(process, reinterpret_cast<const void*>(service + 0x24), &flag, sizeof flag, nullptr) &&
           flag == 1 && ReadProcessMemory(process, slot, &current, sizeof current, nullptr) && current == service;
}

}  // namespace decima
