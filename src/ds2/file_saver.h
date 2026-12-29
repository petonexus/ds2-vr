// Files that are written by a thread of their own, so that no disk is waited for inside a frame of the headset. The thread that
// changes a file hands over its whole text and goes on; for one path the newest text takes the place of one that has not been
// written yet. What is still waiting is written when this ends, and the thread has ended with it.
#pragma once

#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>

namespace ds2 {

class FileSaver {
public:
    // One file, whole, or false. The default makes a neighbour of the file and then gives it the file's place, so a file is
    // never half written.
    using Write = std::function<bool(const std::filesystem::path& path, const std::string& text)>;
    // `say` is told, on the writing thread, of each file that could not be written.
    explicit FileSaver(std::function<void(const std::string& line)> say, Write write = {});

    // Takes the text for a path and returns; the writing is on the other thread.
    void Save(const std::filesystem::path& path, std::string text);
    // Returns once everything handed over before it has been written, for the tests and for whoever needs the file now.
    void Flush();

private:
    void Run(std::stop_token stop);

    std::function<void(const std::string& line)> say_;
    Write write_;
    std::mutex lock_;
    std::condition_variable_any changed_;  // a text came, or a write ended, or the end was asked for
    std::map<std::filesystem::path, std::string> pending_;
    bool writing_ = false;
    std::jthread thread_;  // the last member: it is the first to go, after the writing of what is pending
};

}  // namespace ds2
