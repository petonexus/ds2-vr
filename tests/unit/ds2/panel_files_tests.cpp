// The files of the panel are written by a thread of its own, never on the session's inside a frame of the headset. What the session
// hands over is the newest text of each file, and nothing is lost when the panel ends. A disk that can be held shut stands in for
// a slow one, so that none of it depends on how fast a thread wakes.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "ds2/file_saver.h"
#include "panel_bench.h"

namespace {

using namespace panel_test;
using namespace std::chrono_literals;

constexpr auto kWait = 3s;

// A disk that can be shut: a write begins, and then waits for it to open. Each write that ended is kept, with the thread that made it.
class Disk {
public:
    struct Done {
        fs::path path;
        std::string text;
        std::thread::id thread;
    };

    ds2::FileSaver::Write Writer() {
        return [this](const fs::path& path, const std::string& text) {
            std::unique_lock lock(lock_);
            ++begun_;
            changed_.notify_all();
            changed_.wait_for(lock, kWait, [this] { return !shut_; });
            done_.push_back({path, text, std::this_thread::get_id()});
            return true;
        };
    }
    void Shut() {
        const std::lock_guard lock(lock_);
        shut_ = true;
    }
    void Open() {
        {
            const std::lock_guard lock(lock_);
            shut_ = false;
        }
        changed_.notify_all();
    }
    // Waits until `count` writes have begun, which is when the writer has taken what was handed over.
    void Begun(std::size_t count) {
        std::unique_lock lock(lock_);
        Check(changed_.wait_for(lock, kWait, [&] { return begun_ >= count; }), "the writer takes what was handed over");
    }
    std::vector<Done> Written() {
        const std::lock_guard lock(lock_);
        return done_;
    }

private:
    std::mutex lock_;
    std::condition_variable changed_;
    bool shut_ = false;
    std::size_t begun_ = 0;
    std::vector<Done> done_;
};

// What was written after the first write, by path: the order of two files is nobody's business.
std::map<fs::path, std::string> Rest(const std::vector<Disk::Done>& done) {
    std::map<fs::path, std::string> rest;
    for (std::size_t i = 1; i < done.size(); ++i) rest[done[i].path] = done[i].text;
    return rest;
}

void Newest() {
    Disk disk;
    disk.Shut();
    ds2::FileSaver saver({}, disk.Writer());
    saver.Flush();  // with nothing handed over there is nothing to wait for
    saver.Save("a.json", "one");
    disk.Begun(1);  // the writer has it, and waits for the disk
    saver.Save("a.json", "two");
    saver.Save("b.json", "other");
    saver.Save("a.json", "three");
    Check(disk.Written().empty(), "handing a text over does not wait for the disk");
    disk.Open();
    saver.Flush();
    const auto done = disk.Written();
    Check(done.size() == 3 && done[0].path == "a.json" && done[0].text == "one", "the write that had begun ends");
    const auto rest = Rest(done);
    Check(rest.size() == 2 && rest.at("a.json") == "three" && rest.at("b.json") == "other", "of the rest, the newest text of each path is written, and no other");
    for (const auto& each : done) Check(each.thread != std::this_thread::get_id(), "all of it on a thread of the saver's own");
}

void Ending() {
    Disk disk;
    disk.Shut();
    auto saver = std::make_unique<ds2::FileSaver>(nullptr, disk.Writer());
    saver->Save("a.json", "one");
    disk.Begun(1);
    saver->Save("b.json", "two");
    saver->Save("b.json", "three");
    std::atomic<bool> opened = false;
    std::thread opener([&] {
        std::this_thread::sleep_for(100ms);
        opened = true;
        disk.Open();
    });
    saver.reset();
    Check(opened, "ending waits for the thread, which is stuck on the disk");
    opener.join();
    const auto done = disk.Written();
    Check(done.size() == 2 && done[0].text == "one" && done[1].path == "b.json" && done[1].text == "three", "and writes what was waiting, the newest text");
}

void Failing() {
    std::vector<std::string> said;
    {
        ds2::FileSaver saver([&](const std::string& line) { said.push_back(line); }, [](const fs::path&, const std::string&) { return false; });
        saver.Save("somewhere/fit.json", "x");
        saver.Flush();
        Check(said.size() == 1 && said[0].find("fit.json") != std::string::npos, "a file that cannot be written is said, by name");
    }
    ds2::FileSaver silent(nullptr, [](const fs::path&, const std::string&) { return false; });
    silent.Save("fit.json", "x");
    silent.Flush();
    // The writer runs outside the host's guard, so a write that throws must not end the game: it is said like any other.
    std::vector<std::string> thrown;
    {
        ds2::FileSaver saver([&](const std::string& line) { thrown.push_back(line); },
                             [](const fs::path&, const std::string&) -> bool { throw std::runtime_error("the disk is gone"); });
        saver.Save("somewhere/checklist.json", "x");
        saver.Flush();
        saver.Save("somewhere/fit.json", "y");
    }
    Check(thrown.size() == 2 && thrown[0].find("checklist.json") != std::string::npos, "a write that throws is said, and the writer goes on");
}

// The panel hands its files over: with the disk shut, what the player does goes on, and only the newest of each file is written.
void Wired() {
    Bench bench(false);
    Write(bench.folder / "checklist.json", kList);
    Disk disk;
    disk.Shut();
    bench.Start({}, disk.Writer());
    bench.OpenIt();
    bench.Click("setting.1.more");
    disk.Begun(1);
    bench.Click("setting.1.more");
    bench.Click("setting.1.more");
    Check(bench.Fit("turn_degrees") == 90 && disk.Written().empty(), "clicks on the fit are made while the disk is shut");
    bench.hands.input.right.squeeze = 0.8f;
    bench.Frames(3);
    bench.hands.input.right.squeeze = 0;
    bench.Frames(3);
    bench.Click("check.0.ok");
    bench.Click("check.1.not_ok");
    Check(bench.Ask("panel").Find("list")->Find("marked")->number == 2 && disk.Written().empty(), "and so are marks on the list");
    disk.Open();
    bench.panel->Flush();
    const auto done = disk.Written();
    Check(done.size() == 3 && done[0].path == bench.folder / "fit.json" && Parse(done[0].text).Find("turn_degrees")->number == 60,
          "the fit that was being written ends as it was");
    const auto rest = Rest(done);
    Check(rest.size() == 2 && Parse(rest.at(bench.folder / "fit.json")).Find("turn_degrees")->number == 90, "then the newest fit, with none of those between");
    const auto marks = Parse(rest.at(bench.folder / "checklist.json")).Find("items")->items;
    Check(marks[0].Find("mark")->text == "ok" && marks[1].Find("mark")->text == "not ok", "and the list with both marks");
    for (const auto& each : done) Check(each.thread != std::this_thread::get_id(), "none of it on the thread of the session");
}

// A panel that ends has written what the player set: what was waiting for the disk, and what a quick end would have lost.
void Ends() {
    {
        Bench bench(false);
        Disk disk;
        disk.Shut();
        bench.Start({}, disk.Writer());
        bench.Ask("panel set turn_degrees 60");
        disk.Begun(1);
        bench.Ask("panel set turn_degrees 75");
        std::thread opener([&] {
            std::this_thread::sleep_for(100ms);
            disk.Open();
        });
        bench.panel.reset();
        opener.join();
        const auto done = disk.Written();
        Check(done.size() == 2 && Parse(done[1].text).Find("turn_degrees")->number == 75, "a panel that ends writes what was waiting");
    }
    Bench bench;
    bench.Ask("panel set turn_degrees 90");
    bench.panel.reset();
    Check(Parse(Read(bench.folder / "fit.json")).Find("turn_degrees")->number == 90 && !fs::exists(bench.folder / "fit.json.tmp"),
          "on the disk, whole, with no scrap left");
}

void KeepLayouts() {
    Bench bench(false);
    const auto fit = bench.folder / "fit.json";
    const std::string layouts = R"("control_profile": 1, "control_map": [13,1,2,5,4,3,6,8,7,10,9,11,12], )"
                                R"("control_other": [0,1,2,4,3,5,6,7,8,9,10,12,11])";
    Write(fit, "{" + layouts + "}");
    bench.Start();
    bench.Ask("panel set turn_degrees 90");
    const auto saved = Parse(bench.Kept(fit));
    Check(saved.Find("turn_degrees") && saved.Find("turn_degrees")->number == 90, "the setting changed on disk");
    Check(saved.Find("control_profile") && saved.Find("control_profile")->number == 1 &&
          saved.Find("control_map") && saved.Find("control_map")->items.size() == 13 && saved.Find("control_map")->items[0].number == 13 &&
          saved.Find("control_other") && saved.Find("control_other")->items.size() == 13 && saved.Find("control_other")->items[11].number == 12,
          "the panel keeps the active Index and the spare Touch layout on disk");
}

bool KeepsNeighbour() {
    Bench bench(false);
    const auto fit = bench.folder / "fit.json", neighbour = bench.folder / "fit.json.tmp";
    const auto other = bench.folder / "other.txt";
    Write(fit, "original");
    Write(other, "untouched");
    std::error_code error;
    fs::create_hard_link(other, neighbour, error);
    if (error) Write(neighbour, "untouched");
    ds2::FileSaver saver(nullptr);
    saver.Save(fit, "updated");
    saver.Flush();
    return Read(other) == "untouched" && Read(neighbour) == "untouched" && Read(fit) == "updated";
}

}  // namespace

int main() {
    Newest();
    Ending();
    Failing();
    Wired();
    Ends();
    KeepLayouts();
    Check(KeepsNeighbour(), "an existing neighbour survives an exclusive fit write");
    std::puts("panel_files: all passed");
}
