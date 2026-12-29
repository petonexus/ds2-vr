#include "loader/presented.h"

namespace ds2vr {
namespace {

__declspec(noinline) void Presented(const live::Presented* picture) {
    static std::atomic<std::uint64_t> last;
    last = picture ? picture->id : 0;
}
// Reached only through here, so the compiler keeps it a function of its own.
void (*volatile g_presented)(const live::Presented*) = &Presented;

}  // namespace

void CallPresented(const live::Presented& picture) { g_presented(&picture); }
void* PresentedPlace() { return reinterpret_cast<void*>(g_presented); }

}  // namespace ds2vr
