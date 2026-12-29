// What `ui3d` says about the textures of the game's 3D interface, which a person reads in the game.
#include "ds2/interface_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "interface probe: %s\n", why.c_str());
    std::exit(1);
}

// Numbers that a float and its text agree on.
decima::InterfaceTarget Texture(std::uint32_t width, std::uint32_t height, float scale, bool own = false) {
    decima::InterfaceTarget target;
    target.width = width;
    target.height = height;
    target.scale = scale;
    target.own_scale = own;
    target.created_width = static_cast<std::uint16_t>(width * scale);
    target.created_height = static_cast<std::uint16_t>(height * scale);
    return target;
}

std::size_t Times(const std::string& text, const std::string& part) {
    std::size_t found = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++found;
    return found;
}

}  // namespace

int main() {
    ds2::InterfaceLog log;
    Check(log.Json(false, {}) == R"({"ok": true, "armed": false, "calls": 0, "unread": 0, "default_scale": null, "textures": []})",
          "nothing seen says so: " + log.Json(false, {}));

    log.Note(Texture(1024, 512, 0.5f));
    log.Note(Texture(1024, 512, 0.5f));
    log.NoteUnread();
    const auto text = log.Json(true, 1.0f);
    Check(text == R"({"ok": true, "armed": true, "calls": 3, "unread": 1, "default_scale": 1, "textures": [{"width": 1024, )"
                  R"("height": 512, "scale": 0.5, "own_scale": false, "created_width": 512, "created_height": 256, "count": 2}]})",
          "a kind is told once, with how often and the size made: " + text);

    log.Note(Texture(1024, 512, 0.25f));
    log.Note(Texture(1024, 512, 0.5f, true));
    log.Note(Texture(256, 512, 0.5f));
    const auto kinds = log.Json(true, {});
    Check(Times(kinds, R"("count": )") == 4, "another scale, another source of it and another size are each a kind: " + kinds);

    for (std::uint32_t width = 100; width < 100 + ds2::InterfaceLog::kKinds; ++width) log.Note(Texture(width, 64, 1.0f));
    const auto full = log.Json(true, {});
    Check(Times(full, R"("count": )") == ds2::InterfaceLog::kKinds && Times(full, R"("width": 1024)") == 0 &&
              Times(full, R"("width": 107)") == 1,
          "only the last few kinds are kept: " + full);

    log.Clear();
    Check(log.Json(false, {}) == R"({"ok": true, "armed": false, "calls": 0, "unread": 0, "default_scale": null, "textures": []})",
          "start begins from nothing");

    char answer[256] = "";
    Check(ds2::InterfaceProbeCommand("ui3d", answer, sizeof answer) &&
              std::string(answer).find(R"("ok": false)") != std::string::npos,
          std::string("without the function the command says why: ") + answer);
    Check(ds2::InterfaceProbeCommand("ui3d start", answer, sizeof answer) &&
              std::string(answer).find(R"("ok": false)") != std::string::npos,
          std::string("and start does not arm it: ") + answer);
    Check(!ds2::InterfaceProbeCommand("ui3dx", answer, sizeof answer) && !ds2::InterfaceProbeCommand("ui3d reset", answer, sizeof answer) &&
              !ds2::InterfaceProbeCommand("people", answer, sizeof answer),
          "and nothing else is its");
    std::puts("interface probe: all passed");
}
