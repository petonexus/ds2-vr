// A buffer given to a shader by address has no bounds on a card: one read outside takes the device away from the game (seen on
// 21 December on a real card: DEVICE_HUNG in the sky pass, "MMU Fault"). Software D3D12 lets it pass, so every compiled shader of
// the mod is read here instead of run. An address may be made of the pixel's own place, after the shader has left for a pixel
// outside, and of constants. A place moved by a table, by a number or by data has to be limited on both sides first. HLSL runs both
// sides of `||`, `&&` and `?:`, so a test beside the read does not hold it back.
//
// Two kinds of memory are not reached by address, so they are not counted here. A texture has bounds of its own on the card, which
// drops a write outside. The memory that the threads of one group share (g0, g1...) is no part of the card's memory: a place outside
// spoils that group's numbers, as D3D11 describes it, and with them the picture. It does not take the device away.
#include <windows.h>

#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "EveryShader.h"
#include "region_bench.h"

namespace {

// Of one component: whether it depends on the pixel or on data, and which of its sides are known to be inside.
struct Known {
    bool place = false, low = true, high = true;
    bool operator==(const Known&) const = default;
};
Known Both(Known a, Known b) { return {a.place || b.place, a.low && b.low, a.high && b.high}; }

std::vector<std::string> Operands(const std::string& text) {
    std::vector<std::string> out(1);
    int depth = 0;
    for (const char c : text) {
        depth += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
        if (c == ',' && !depth) out.emplace_back();
        else if (c != ' ' && c != '-' && c != '|') out.back() += c;
    }
    return out;
}

class Reader {
public:
    int accesses = 0;

    // The first line that reaches memory at a place that is not held inside, or nothing.
    std::string Fault(const std::string& code) {
        for (int pass = 0; pass < 2; ++pass) {  // twice: a loop hands its registers to its own beginning
            std::istringstream lines(code);
            for (std::string line; std::getline(lines, line);) if (!Step(line)) return line;
        }
        return {};
    }

private:
    Known Of(const std::string& operand, std::size_t component) const {
        const auto dot = operand.rfind('.');
        const auto swizzle = dot == std::string::npos ? "" : operand.substr(dot + 1);
        const char c = swizzle.empty() ? 'x' : swizzle.size() == 1 ? swizzle[0] : swizzle[std::min(component, swizzle.size() - 1)];
        if (operand.starts_with("icb[")) return {true, false, false};
        if (operand.starts_with("vThreadID")) return {true, left_, left_};
        if (operand.starts_with("v")) return {true, false, false};
        if (!operand.starts_with("r")) return {};  // constants and numbers
        const auto found = registers_.find(operand.substr(0, dot) + '.' + c);
        return found == registers_.end() ? Known{} : found->second;
    }

    bool Step(const std::string& line) {
        const auto start = line.find_first_not_of(' ');
        if (start == std::string::npos || line[start] == '/' || line[start] == '#') return true;
        const auto space = line.find(' ', start);
        const auto name = line.substr(start, space - start);
        if (name == "ret") left_ = left_ || (compared_[0] && compared_[1]);
        if (name.starts_with("dcl_uav_typed_texture")) textures_.insert(line.substr(line.find_last_of(' ') + 1));
        if (space == std::string::npos || name.starts_with("dcl_")) return true;
        const auto parts = Operands(line.substr(space));
        const auto is = [&](const char* begin) { return name.starts_with(begin); };
        const bool atomic = name.find("atomic") != std::string::npos;
        if (atomic) {
            const auto& at = parts[is("imm_") ? 1 : 0];
            if (!at.starts_with("g") && !textures_.contains(at.substr(0, at.find('.')))) {
                // In a buffer. The place is one number, or in a structured one the element and the byte in it.
                ++accesses;
                const auto& place = parts[is("imm_") ? 2 : 1];
                for (std::size_t i = 0; i < 2; ++i) if (const auto part = Of(place, i); !part.low || !part.high) return false;
            }
        }
        const bool memory = is("ld_raw") || is("ld_structured") || is("store_raw") || is("store_structured");
        const bool shared = memory && (is("store") ? parts.front() : parts.back()).starts_with("g");
        if (memory && !shared) {
            ++accesses;
            for (std::size_t i = 1; i + 1 < parts.size(); ++i) {
                const auto at = Of(parts[i], 0);
                if (!at.low || !at.high) return false;
            }
            if (is("store")) return true;
        }
        const bool compares = is("uge") || is("ult") || is("ige") || is("ilt") || is("ieq") || is("ine") || is("lt") || is("ge") || name == "eq" || name == "ne";
        if (compares) for (std::size_t i = 1; i < parts.size(); ++i) for (int axis = 0; axis < 2; ++axis)
            if (parts[i] == (axis ? "vThreadID.y" : "vThreadID.x")) compared_[axis] = true;
        if (parts.empty() || !parts[0].starts_with("r")) return true;
        const auto dot = parts[0].rfind('.');
        const std::string mask = parts[0].substr(dot + 1), letters = "xyzw";
        std::vector<Known> results;
        for (const char c : mask) {
            const auto component = letters.find(c);
            Known out;
            bool number = false, first = true;
            for (std::size_t i = 1; i < parts.size() && !compares; ++i) {
                const auto in = Of(parts[i], component);
                number |= parts[i].starts_with("l(");
                if (first) out = in;
                else if (name == "imax") out = {out.place || in.place, true, out.high && in.high};
                else if (name == "imin") out = {out.place || in.place, out.low && in.low, true};
                else if (name == "umin") out = {out.place || in.place, true, true};
                else out = Both(out, in);
                first = false;
            }
            if (memory || atomic || is("ld") || is("sample") || is("ftoi") || is("ftou") || (is("iadd") && number && out.place)) out = {true, false, false};
            results.push_back(out);
        }
        for (std::size_t i = 0; i < mask.size(); ++i) registers_[parts[0].substr(0, dot) + '.' + mask[i]] = results[i];
        return true;
    }

    std::map<std::string, Known> registers_;
    std::set<std::string> textures_;  // that the shader writes, as u2
    std::array<bool, 2> compared_{};
    bool left_ = false;  // a pixel outside has gone
};

const std::string kStart = "uge r0.x, vThreadID.x, cb0[0].x\nuge r0.y, vThreadID.y, cb0[0].y\nor r0.x, r0.y, r0.x\nif_nz r0.x\n  ret \nendif \n";
const std::string kMoved = "iadd r5.xy, vThreadID.xyxx, icb[r4.w + 0].xyxx\n";
const std::string kRead = "ishl r5.y, r5.z, l(2)\nimad r5.z, r5.w, cb0[0].z, r5.y\nld_raw_indexable(raw_buffer)(mixed) r5.z, r5.z, t0.xxxx\n";

void KnowsTheFault() {
    const auto good = [](const std::string& code) { return Reader().Fault(code).empty(); };
    bench::Check(good(kStart + kMoved + "imax r5.zw, r2.xxxy, r5.xxxy\nimin r5.zw, r2.zzzw, r5.zzzw\n" + kRead), "a limited place is fine");
    bench::Check(!good(kStart + kMoved + "mov r5.zw, r5.xxxy\n" + kRead), "a place that a table has moved is not");
    bench::Check(!good(kStart + kMoved + "imax r5.zw, r2.xxxy, r5.xxxy\n" + kRead), "nor one with a single limit");
    bench::Check(!good(kStart + "iadd r5.zw, vThreadID.xxxy, l(0, 0, 0, -1)\n" + kRead), "nor the row above");
    bench::Check(!good("mov r5.zw, vThreadID.xxxy\n" + kRead), "nor any place before the pixels outside have left");
    const std::string texture = "dcl_uav_typed_texture2d (uint,uint,uint,uint) u2\n", shared = "ld_structured r5.zw, r4.w, l(0), g3.xxxy\n";
    bench::Check(good(texture + "atomic_umax u2, r4.zwzz, r3.z\nimm_atomic_iadd r3.x, g4, l(0), l(1)\n"), "a texture and the group's own memory are fine");
    const std::string held = "umin r5.x, r5.x, cb0[1].x\nmov r5.y, l(0)\n";
    bench::Check(!good(kStart + texture + kMoved + "atomic_umax u3, r5.xyxx, r3.z\n"), "adding to a buffer at a place that has moved is not");
    bench::Check(!good(kStart + texture + kMoved + "imm_atomic_iadd r3.x, u3, r5.x, l(1)\n"), "nor when the shader asks what was there");
    bench::Check(!good(kStart + kMoved + "umin r5.x, r5.x, cb0[1].x\natomic_umax u3, r5.xyxx, r3.z\n"), "nor when only one of the two numbers of the place is limited");
    bench::Check(good(kStart + texture + kMoved + held + "atomic_umax u3, r5.xyxx, r3.z\nimm_atomic_iadd r3.x, u3, r5.x, l(1)\n"), "with a limited place both are");
    bench::Check(good(shared + "store_structured g3.x, r7.x, l(0), r5.z\n"), "the group's own memory may be read and written");
    bench::Check(!good(kStart + shared + kRead), "a place that came out of it is not limited");
    bench::Check(!good(kStart + "imm_atomic_iadd r5.z, g4, l(0), l(1)\nmov r5.w, l(0)\n" + kRead), "nor one that was counted there");
    bench::Check(!good(kStart + shared + "store_structured u1.x, r5.z, l(0), g3.x\n"), "nor may it lead to a write in a buffer");
}

}  // namespace

int main() {
    KnowsTheFault();
    int by_address = 0, splats = 0;
    for (const auto& shader : kEveryShader) {
        Microsoft::WRL::ComPtr<ID3DBlob> text;
        bench::Must(SUCCEEDED(D3DDisassemble(shader.code, shader.size, 0, nullptr, &text)), "the compiled shader can be read");
        Reader reader;
        const std::string code(static_cast<const char*>(text->GetBufferPointer()));
        // WARP intermittently lost the device in the two splat passes. Keep their hand and neighbour reads direct.
        const std::string_view name = shader.name;
        if (name == "WarpSplatCS" || name == "WarpSplatBeforeCS") {
            ++splats;
            bench::Check(code.find("cb0[r") == std::string::npos && code.find("icb[r") == std::string::npos,
                         "splat reads hands and neighbours from fixed slots");
        }
        const auto fault = reader.Fault(code);
        std::printf("%s: %d reads and writes by address%s%s\n", shader.name, reader.accesses / 2, fault.empty() ? "" : ", not held inside: ", fault.c_str());
        bench::Check(fault.empty(), "every address in a compiled shader stays inside its buffer");
        by_address += reader.accesses > 0;
    }
    bench::Check(splats == 2, "both splat passes were checked");
    bench::Check(std::size(kEveryShader) >= 10 && by_address >= 1, "all shaders of the mod are here, the sky pass among them");
    return 0;
}
