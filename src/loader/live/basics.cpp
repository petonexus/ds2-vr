#include "loader/live/command.h"

namespace ds2vr {
namespace {

const Register status("status", "what is running, and how well", [](Live& live, const Words&) {
    const Host::Status now = live.host.Now();
    return core::Json()
        .Add("ok", true)
        .Add("running", now.running)
        .Add("version", now.version)
        .Add("frames", now.frames)
        .Add("fps", now.frames_per_second)
        .Add("hooks", now.hooks)
        .Add("faults", now.faults)
        .Add("last_fault", now.last_fault)
        .Add("dll", Utf8(live.reloader.dll().wstring()))
        .Text();
});

const Register job("job", "<dll> start an isolated queue build and suspend polling", [](Live& live, const Words& words) {
    if (words.size() != 1) return Refuse("give one build");
    std::string why;
    const std::u8string dll(words[0].begin(), words[0].end());
    const bool ok = live.reloader.Load(dll, why, true);
    return core::Json().Add("ok", ok).Add("why", why).Add("version", live.host.Now().version).Text();
});

const Register reload("reload", "[dll] load the mod again, or another build of it, and watch that one from here on",
                      [](Live& live, const Words& words) {
                          const std::u8string path(words.empty() ? u8"" : std::u8string(words[0].begin(), words[0].end()));
                          std::string why;
                          const bool ok = live.reloader.Load(path.empty() ? live.reloader.dll() : path, why);
                          return core::Json().Add("ok", ok).Add("why", why).Add("version", live.host.Now().version).Text();
                      });

}  // namespace
}  // namespace ds2vr
