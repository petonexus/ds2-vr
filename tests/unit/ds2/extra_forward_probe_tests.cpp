// What `tech29` says about what the game draws at a reduced size, which a person reads in the game.
#include "ds2/extra_forward_probe.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "extra forward probe: %s\n", why.c_str());
    std::exit(1);
}

decima::ExtraForwardDraw Draw(std::int32_t view, std::uint32_t half, std::uint32_t quarter, std::uint32_t extra,
                              std::uint32_t others = 0, std::uint32_t unread = 0) {
    decima::ExtraForwardDraw draw;
    draw.view = view;
    draw.half = half;
    draw.quarter = quarter;
    draw.extra = extra;
    draw.unread = unread;
    draw.items = half + quarter + extra + others + unread;
    draw.width = 960;
    draw.height = 540;
    return draw;
}

std::size_t Times(const std::string& text, const std::string& part) {
    std::size_t found = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++found;
    return found;
}

}  // namespace

int main() {
    ds2::ExtraForwardLog log;
    const std::string empty = R"({"ok": true, "armed": false, "frame": null, "frames": 0, "calls": 0, "with_extra": 0, "recent": []})";
    Check(log.Json(false, {}) == empty, "nothing seen says so: " + log.Json(false, {}));

    log.Note(7, Draw(0, 2, 1, 5, 3, 1));
    const auto one = log.Json(true, 8);
    Check(one == R"({"ok": true, "armed": true, "frame": 8, "frames": 1, "calls": 1, "with_extra": 1, "recent": [{"frame": 7, "views": )"
                 R"([{"view": 0, "items": 12, "half": 2, "quarter": 1, "extra": 5, "unread": 1, "width": 960, "height": 540}]}]})",
          "a call is told with its view, its items by technique and the target's size: " + one);

    log.Note(7, Draw(1, 0, 0, 4));
    const auto pair = log.Json(true, 7);
    Check(Times(pair, R"("frame": 7)") == 2 && Times(pair, R"("view": )") == 2 && Times(pair, R"("views": )") == 1 &&
              pair.find(R"("frames": 1, "calls": 2, "with_extra": 1)") != std::string::npos,
          "the second eye of the same frame joins it, and the frame counts once: " + pair);

    log.Note(8, Draw(0, 1, 0, 0));
    log.Note(8, Draw(1, 0, 0, 0, 2));
    const auto next = log.Json(true, 8);
    Check(Times(next, R"("views": )") == 2 && next.find(R"("frames": 2, "calls": 4, "with_extra": 1)") != std::string::npos,
          "a new frame number starts a frame, and one with nothing of technique 29 is not counted for it: " + next);

    // The eyes do not have to be in every frame: a frame with only the second eye, after one with only the first, is the next one.
    ds2::ExtraForwardLog alternate;
    alternate.Note(7, Draw(0, 0, 0, 1));
    alternate.Note(8, Draw(1, 0, 0, 1));
    const auto alternate_text = alternate.Json(true, 8);
    Check(Times(alternate_text, R"("views": )") == 2 && alternate_text.find(R"("frames": 2, "calls": 2, "with_extra": 2)") != std::string::npos,
          "another frame number is another frame, though the view comes after the one before: " + alternate_text);

    // A frame number that does not move (it cannot be read, or it is not one) still gives the frames by the order of the views.
    ds2::ExtraForwardLog stuck;
    stuck.Note(5, Draw(0, 0, 0, 1));
    stuck.Note(5, Draw(1, 0, 0, 1));
    stuck.Note(5, Draw(0, 0, 0, 1));
    stuck.Note(5, Draw(1, 0, 0, 1));
    const auto stuck_text = stuck.Json(true, 5);
    Check(Times(stuck_text, R"("views": )") == 2 && stuck_text.find(R"("frames": 2, "calls": 4, "with_extra": 2)") != std::string::npos,
          "a view that does not come after the one before starts the next frame: " + stuck_text);

    ds2::ExtraForwardLog unnumbered;
    unnumbered.Note({}, Draw(0, 0, 0, 1));
    unnumbered.Note({}, Draw(1, 0, 0, 0));
    unnumbered.Note({}, Draw(0, 0, 0, 0));
    const auto unnumbered_text = unnumbered.Json(true, {});
    Check(Times(unnumbered_text, R"("frame": null)") == 3 && unnumbered_text.find(R"("frames": 2, "calls": 3, "with_extra": 1)") != std::string::npos,
          "without a frame number they are told apart by the views alone: " + unnumbered_text);

    ds2::ExtraForwardLog unread;
    unread.Note(1, Draw(-1, 0, 0, 0, 0, 3));
    unread.Note(1, Draw(-1, 0, 0, 0, 0, 3));
    Check(unread.Json(true, 1).find(R"("frames": 2, "calls": 2)") != std::string::npos,
          "a view that could not be read cannot be told to follow another: " + unread.Json(true, 1));

    ds2::ExtraForwardLog many;
    for (std::uint32_t view = 0; view < ds2::ExtraForwardLog::kViews + 1; ++view) many.Note(3, Draw(static_cast<std::int32_t>(view), 0, 0, 1));
    const auto many_text = many.Json(true, 3);
    const std::string second = R"({"frame": 3, "views": [)";
    const auto split = many_text.find(second, many_text.find(second) + 1);
    Check(Times(many_text, R"("views": )") == 2 && many_text.find(R"("frames": 2, "calls": 5)") != std::string::npos &&
              split != std::string::npos && many_text.substr(0, split).find(R"("view": 3)") != std::string::npos &&
              many_text.substr(split).find(R"("view": 3)") == std::string::npos && many_text.substr(split).find(R"("view": 4)") != std::string::npos,
          "a frame holds four views, and the fifth is the start of the next: " + many_text);

    ds2::ExtraForwardLog old;
    for (std::uint32_t frame = 100; frame < 100 + ds2::ExtraForwardLog::kFrames + 3; ++frame) old.Note(frame, Draw(0, 0, 0, 1));
    const auto old_text = old.Json(true, 111);
    Check(Times(old_text, R"("views": )") == ds2::ExtraForwardLog::kFrames && Times(old_text, R"("frame": 100)") == 0 &&
              Times(old_text, R"("frame": 103)") == 1 && Times(old_text, R"("frame": 110)") == 1 &&
              old_text.find(R"("frames": 11, "calls": 11, "with_extra": 11)") != std::string::npos,
          "only the last frames are kept, and the totals go on counting: " + old_text);

    log.Clear();
    Check(log.Json(false, {}) == empty, "start begins from nothing: " + log.Json(false, {}));

    // Totals cover the entire capture. They separate the time inside the game function from reading its input,
    // even after the corresponding frame has left the short list. Two jobs may finish in the opposite order.
    ds2::ExtraForwardLog jobs;
    Check(!jobs.active(), "a fresh probe has no clock or item reads on the game's jobs");
    const auto token = jobs.Start();
    const auto first = Draw(0, 1, 2, 3, 4, 7), second_eye = Draw(1, 2, 0, 0);
    jobs.Note(1, first, token);
    jobs.Note(1, second_eye, token);
    jobs.Finish(token, second_eye, 320, 110, 40);
    jobs.Finish(token, first, 1500, 420, 240);
    jobs.Finish(token, Draw(-1, 0, 0, 0, 0, 2), 75, {}, 2);
    jobs.Finish(token, Draw(3, 0, 1, 1), 100, 10, 1);
    for (unsigned frame = 2; frame <= 11; ++frame) {
        jobs.Note(frame, first, token);
        jobs.Finish(token, first, 50, 25, 6);
    }
    jobs.Stop();
    const auto costs = jobs.Json(false, {});
    Check(!jobs.active() && costs.find(R"("view_0": {"completed": 11, "items": 187, "half": 11, "quarter": 22, "extra": 33, "unread": 77)") != costs.npos &&
              costs.find(R"("wall_us": 2000, "longest_us": 1500, "cpu_us": 670, "cpu_samples": 11, "probe_us": 300)") != costs.npos,
          "the full capture by view with separate time spent reading: " + costs);
    Check(costs.find(R"("view_1": {"completed": 1, "items": 2)") != costs.npos && costs.find(R"("other_views": {"completed": 1)") != costs.npos &&
              costs.find(R"("unknown": {"completed": 1)") != costs.npos && costs.find(R"("cpu_us": 0, "cpu_samples": 0)") != costs.npos,
          "additional and unread views and clocks stay separate: " + costs);
    Check(jobs.Start() != token, "a new capture has a fresh number");
    jobs.Note(12, first, token);
    jobs.Finish(token, first, 9000, 1000, 2500);
    jobs.Stop();
    Check(jobs.Json(false, {}) == empty, "a job already running when stopped cannot leak into the next capture");

    char answer[256] = "";
    Check(ds2::ExtraForwardCommand("tech29", answer, sizeof answer) && std::string(answer).find(R"("ok": false)") != std::string::npos,
          std::string("without the function the command says why: ") + answer);
    Check(ds2::ExtraForwardCommand("tech29 start", answer, sizeof answer) && std::string(answer).find(R"("ok": false)") != std::string::npos,
          std::string("and start does not arm it: ") + answer);
    Check(ds2::ExtraForwardCommand("tech29 stop", answer, sizeof answer), "stop is its too");
    Check(!ds2::ExtraForwardCommand("tech29x", answer, sizeof answer) && !ds2::ExtraForwardCommand("tech29 reset", answer, sizeof answer) &&
              !ds2::ExtraForwardCommand("tech", answer, sizeof answer) && !ds2::ExtraForwardCommand("ui3d", answer, sizeof answer),
          "and nothing else is its");
    std::puts("extra forward probe: all passed");
}
