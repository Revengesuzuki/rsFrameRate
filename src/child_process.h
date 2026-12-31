// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rsfr {

// What comes after that many bytes without a line break is dropped.
constexpr std::size_t kLongestLine = 1 << 20;

// When the program is asked to stop, the games end first. They have a process group of their own, so
// Ctrl+C doesn't reach them. On Windows the system does that.
void stopGamesOnSignals();
// A closed stdin, stdout or stderr would give its number to a pipe or a file of this program.
void openStandardStreams();
// While one of these exists, a signal only ends the games, and the program has the time to remove its files.
// At all other times the program ends at once. With several, that is so until the first one is gone.
class Playing {
public:
    Playing();
    ~Playing();
    Playing(const Playing&) = delete;
    Playing& operator=(const Playing&) = delete;
};
// The signal that came, or 0.
int stopSignal();

struct ProcessResult {
    bool started = false;
    bool timedOut = false;
    int exitCode = -1;
    std::string unfinished;  // the last line, when it had no line break
    std::string error;  // why it could not start, or the signal that ended it
};

// Runs a program without a shell. A name without a folder is looked up in the PATH and nowhere else. stdout and stderr go to `onLine` together,
// one line at a time. On a timeout the program and its children are killed.
ProcessResult runProcess(const std::vector<std::string>& command, const std::filesystem::path& dir,
                         const std::vector<std::pair<std::string, std::string>>& env,
                         double timeoutSeconds,
                         const std::function<void(std::string_view)>& onLine);

}  // namespace rsfr
