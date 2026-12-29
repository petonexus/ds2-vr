#include "loader/faults.h"
#include "loader/live/command.h"

namespace ds2vr {
namespace {

const Register faults("faults", "the last five caught faults, newest first", [](Live&, const Words&) {
    return RecentFaults();
});

}  // namespace
}  // namespace ds2vr
