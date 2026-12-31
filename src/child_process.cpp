// SPDX-License-Identifier: GPL-3.0-or-later
#include "child_process.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

#ifdef _WIN32
#include <windows.h>

#include <cwctype>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
extern char** environ;
#endif

namespace rsfr {
namespace {

// Cuts the byte stream into lines.
class LineSplitter {
public:
    explicit LineSplitter(const std::function<void(std::string_view)>& f) : onLine(f) {}
    void add(const char* data, std::size_t n) {
        for (std::string_view rest(data, n); !rest.empty();) {
            const auto end = rest.find('\n');
            buffer.append(rest.substr(0, std::min(end, kLongestLine - buffer.size())));
            if (end == std::string_view::npos) return;
            emit(buffer);
            buffer.clear();
            rest.remove_prefix(end + 1);
        }
    }
    void finish() {
        if (!buffer.empty()) emit(buffer);
    }
    const std::string& unfinished() const { return buffer; }

private:
    void emit(std::string_view line) {
        if (line.ends_with('\r')) line.remove_suffix(1);
        onLine(line);
    }
    const std::function<void(std::string_view)>& onLine;
    std::string buffer;
};

constexpr const char* kNotInPath = "it is not in the PATH";

using Clock = std::chrono::steady_clock;

}  // namespace

#ifndef _WIN32

namespace {

std::atomic<pid_t> games[64];  // as many as `jobs` can be
std::atomic<int> stopped{0};
std::atomic<int> playing{0};  // how many Playing exist
static_assert(std::atomic<pid_t>::is_always_lock_free && std::atomic<int>::is_always_lock_free);

extern "C" void onStop(int signal) {
    if (!playing) {
        ::signal(signal, SIG_DFL);
        raise(signal);  // comes when this function is over
        return;
    }
    const int before = errno;
    stopped = signal;
    for (const auto& game : games)
        if (const pid_t pid = game; pid > 0) kill(-pid, SIGKILL);
    errno = before;
}

// Keeps a game on the list while it runs.
class Listed {
public:
    explicit Listed(pid_t pid) {
        for (auto& game : games) {
            pid_t none = 0;
            if (game.compare_exchange_strong(none, pid)) {
                place = &game;
                break;
            }
        }
        if (stopped) kill(-pid, SIGKILL);  // it came before this one was on the list
    }
    ~Listed() {
        if (place) *place = 0;
    }
    Listed(const Listed&) = delete;
    Listed& operator=(const Listed&) = delete;

private:
    std::atomic<pid_t>* place = nullptr;
};

#ifndef __linux__
// Linux ends the game when this program is killed without a chance to do it. Elsewhere a second process looks after that.
class Watcher {
public:
    explicit Watcher(pid_t game) {
        const pid_t tool = getpid();
        pid = fork();
        if (pid != 0) return;
        // Other threads may have held any lock when this began, so only plain system calls are allowed here.
        setpgid(0, 0);
        for (int fd = 0; fd < 1024; ++fd) close(fd);
        while (getppid() == tool) usleep(200000);
        kill(-game, SIGKILL);
        _exit(0);
    }
    ~Watcher() {
        if (pid <= 0) return;
        kill(pid, SIGKILL);
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;

private:
    pid_t pid;
};
#endif

// The system would also look in the folder that the game starts in, when the PATH has an empty or a relative
// entry. The files there belong to somebody's project.
std::optional<std::string> findProgram(const std::string& name) {
    if (name.find('/') != std::string::npos) return name;
    const char* value = std::getenv("PATH");
    std::string_view rest = value ? value : "/usr/bin:/bin";
    while (!name.empty() && !rest.empty()) {
        const auto end = std::min(rest.find(':'), rest.size());
        const std::string file = std::string(rest.substr(0, end)) + "/" + name;
        std::error_code ignored;
        if (file.front() == '/' && end > 0 && std::filesystem::is_regular_file(file, ignored) && access(file.c_str(), X_OK) == 0)
            return file;
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return std::nullopt;
}

}  // namespace

Playing::Playing() { ++playing; }
// Ends the way the signal would have ended it, now that the games and their files are gone.
Playing::~Playing() {
    if (--playing > 0) return;
    if (stopped) {
        ::signal(stopped, SIG_DFL);
        raise(stopped);
    }
}

void stopGamesOnSignals() {
    // The program that started this one may ignore the news of ended processes. Then nobody keeps their exit codes.
    ::signal(SIGCHLD, SIG_DFL);
    for (const int signal : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) {
        struct sigaction now {};
        // nohup and the background of a shell ignore some, and that has to stay so.
        if (sigaction(signal, nullptr, &now) != 0 || now.sa_handler == SIG_IGN) continue;
        now = {};
        now.sa_handler = onStop;
        now.sa_flags = SA_RESTART;
        sigaction(signal, &now, nullptr);
    }
}

void openStandardStreams() {
    for (const int fd : {0, 1, 2})
        if (fcntl(fd, F_GETFD) < 0) [[maybe_unused]] const int same = open("/dev/null", O_RDWR);  // takes the lowest free number
}

int stopSignal() { return stopped; }

ProcessResult runProcess(const std::vector<std::string>& command, const std::filesystem::path& dir,
                         const std::vector<std::pair<std::string, std::string>>& env,
                         double timeoutSeconds,
                         const std::function<void(std::string_view)>& onLine) {
    ProcessResult result;
    const auto program = findProgram(command[0]);
    if (!program) {
        result.error = kNotInPath;
        return result;
    }

    // Everything the child needs is built before fork: other threads may hold
    // the allocator's lock at that moment.
    std::vector<char*> argv;
    for (const auto& a : command) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    std::vector<std::string> vars;
    for (char** e = environ; *e; ++e) {
        const std::string_view entry = *e;
        bool replaced = false;
        for (const auto& [k, v] : env)
            replaced = replaced || (entry.starts_with(k) && entry.substr(k.size()).starts_with('='));
        if (!replaced) vars.emplace_back(entry);
    }
    for (const auto& [k, v] : env) vars.push_back(k + "=" + v);
    std::vector<char*> envp;
    for (auto& v : vars) envp.push_back(v.data());
    envp.push_back(nullptr);
    const std::string where = dir.string();

    int out[2], fail[2];
    if (pipe(out) != 0) {
        result.error = std::strerror(errno);
        return result;
    }
    if (pipe(fail) != 0) {
        result.error = std::strerror(errno);
        close(out[0]);
        close(out[1]);
        return result;
    }
    for (const int fd : {out[0], out[1], fail[0], fail[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);

    [[maybe_unused]] const pid_t tool = getpid();
    const pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
#ifdef __linux__
        // When this program is killed without a chance to end the game.
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != tool) _exit(127);
#endif
        const int null = open("/dev/null", O_RDONLY);
        dup2(null, 0);
        dup2(out[1], 1);
        dup2(out[1], 2);
        if (chdir(where.c_str()) == 0) {
            environ = envp.data();
            execvp(program->c_str(), argv.data());
        }
        const int e = errno;
        [[maybe_unused]] const auto n = write(fail[1], &e, sizeof e);
        _exit(127);
    }
    const int forkError = errno;
    close(out[1]);
    close(fail[1]);
    if (pid < 0) {
        result.error = std::strerror(forkError);
        close(out[0]);
        close(fail[0]);
        return result;
    }
    setpgid(pid, pid);

    int e = 0;
    ssize_t got;
    do got = read(fail[0], &e, sizeof e);
    while (got < 0 && errno == EINTR);
    close(fail[0]);
    if (got == static_cast<ssize_t>(sizeof e)) {
        waitpid(pid, nullptr, 0);
        close(out[0]);
        result.error = std::strerror(e);
        return result;
    }
    result.started = true;
    const Listed listed(pid);
#ifndef __linux__
    const Watcher watcher(pid);
#endif

    LineSplitter lines(onLine);
    const auto deadline = Clock::now() + std::chrono::duration<double>(timeoutSeconds);
    auto expired = [&] { return Clock::now() >= deadline; };
    char buf[65536];
    int status = 0;
    bool exited = false;
    for (;;) {
        pollfd p{out[0], POLLIN, 0};
        const int ready = poll(&p, 1, 50);
        if (ready > 0) {
            const ssize_t n = read(out[0], buf, sizeof buf);
            if (n > 0) {
                lines.add(buf, static_cast<std::size_t>(n));
                if (!expired()) continue;
            } else if (n == 0) {
                break;
            } else if (errno != EINTR) {
                break;
            }
        }
        // A child that outlives the game keeps the pipe open, so watch the game itself.
        if (!exited && waitpid(pid, &status, WNOHANG) == pid) exited = true;
        else if (exited && ready == 0) break;
        if (expired()) {
            result.timedOut = true;
            break;
        }
    }
    if (!exited && !result.timedOut) {
        // Output closed but still running.
        while (waitpid(pid, &status, WNOHANG) == 0) {
            if (expired()) {
                result.timedOut = true;
                break;
            }
            usleep(5000);
        }
        exited = !result.timedOut;
    }
    kill(-pid, SIGKILL);
    if (!exited) waitpid(pid, &status, 0);
    close(out[0]);
    lines.finish();
    result.unfinished = lines.unfinished();

    if (WIFEXITED(status)) result.exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status) && !result.timedOut)
        result.error = std::string("killed by ") + strsignal(WTERMSIG(status));
    return result;
}

#else

namespace {

std::mutex gamesLock;
std::set<HANDLE> games;  // the jobs that hold them
std::atomic<int> stopped{0};
std::atomic<int> playing{0};  // how many Playing exist
HANDLE cleaned = nullptr;  // an event for the end of Playing

// Windows calls this on a thread of its own, for Ctrl+C, Ctrl+Break and when the console is closed.
BOOL WINAPI onStop(DWORD event) {
    if (!playing) return FALSE;
    stopped = 1;
    {
        const std::lock_guard lock(gamesLock);
        for (const HANDLE job : games) TerminateJobObject(job, 1);
    }
    // After a closed console the program ends as soon as this returns.
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) WaitForSingleObject(cleaned, 4000);
    return TRUE;
}

// Keeps a game on the list while it runs.
class Listed {
public:
    explicit Listed(HANDLE j) : job(j) {
        const std::lock_guard lock(gamesLock);
        games.insert(job);
        if (stopped) TerminateJobObject(job, 1);  // it came before this one was on the list
    }
    ~Listed() {
        const std::lock_guard lock(gamesLock);
        games.erase(job);
    }
    Listed(const Listed&) = delete;
    Listed& operator=(const Listed&) = delete;

private:
    HANDLE job;
};

}  // namespace

void stopGamesOnSignals() {
    cleaned = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(onStop, TRUE);
}
void openStandardStreams() {}
int stopSignal() { return stopped; }
Playing::Playing() { ++playing; }
// Ends the way Ctrl+C would have ended it, now that the games and their files are gone.
Playing::~Playing() {
    if (--playing > 0) return;
    if (stopped) {
        SetEvent(cleaned);
        std::fflush(nullptr);
        ExitProcess(static_cast<UINT>(STATUS_CONTROL_C_EXIT));
    }
}

namespace {

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string lastError() {
    char buf[256] = {};
    const DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                   GetLastError(), 0, buf, sizeof buf, nullptr);
    std::string s(buf, n);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == '.')) s.pop_back();
    return s;
}

// The system would look in the current folder before the PATH, and the files there belong to somebody's project.
std::optional<std::wstring> findProgram(const std::wstring& name) {
    if (name.find_first_of(L"/\\:") != std::wstring::npos) return name;
    const wchar_t* value = _wgetenv(L"PATH");
    std::wstring rest = value ? value : L"";
    while (!name.empty() && !rest.empty()) {
        const auto end = std::min(rest.find(L';'), rest.size());
        std::wstring folder = rest.substr(0, end);
        rest.erase(0, end + 1);
        std::erase(folder, L'"');
        if (!std::filesystem::path(folder).is_absolute()) continue;
        for (const std::wstring& file : {folder + L"\\" + name + L".exe", folder + L"\\" + name}) {
            // Without a dot Windows would add .exe to it again.
            if (file.size() == folder.size() + 1 + name.size() && name.find(L'.') == std::wstring::npos) continue;
            const DWORD what = GetFileAttributesW(file.c_str());
            if (what != INVALID_FILE_ATTRIBUTES && !(what & FILE_ATTRIBUTE_DIRECTORY)) return file;
        }
    }
    return std::nullopt;
}

// The inverse of CommandLineToArgvW.
std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L'"';
}

std::wstring environmentWith(const std::vector<std::pair<std::string, std::string>>& env) {
    auto upper = [](std::wstring s) {
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
        return s;
    };
    std::map<std::wstring, std::wstring> all;
    wchar_t* block = GetEnvironmentStringsW();
    for (const wchar_t* p = block; *p; p += std::wcslen(p) + 1) {
        const std::wstring entry = p;
        const auto eq = entry.find(L'=', 1);
        if (eq != std::wstring::npos) all[upper(entry.substr(0, eq))] = entry;
    }
    FreeEnvironmentStringsW(block);
    for (const auto& [k, v] : env) all[upper(wide(k))] = wide(k) + L"=" + wide(v);
    std::wstring out;
    for (const auto& [k, v] : all) out += v + L'\0';
    return out + L'\0';
}

}  // namespace

ProcessResult runProcess(const std::vector<std::string>& command, const std::filesystem::path& dir,
                         const std::vector<std::pair<std::string, std::string>>& env,
                         double timeoutSeconds,
                         const std::function<void(std::string_view)>& onLine) {
    ProcessResult result;
    const auto program = findProgram(wide(command[0]));
    if (!program) {
        result.error = kNotInPath;
        return result;
    }
    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0)) {
        result.error = lastError();
        return result;
    }
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    HANDLE null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                              OPEN_EXISTING, 0, nullptr);

    // Only these two handles are inherited. Otherwise a run started by another
    // thread would keep this pipe open.
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> attributes(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    InitializeProcThreadAttributeList(list, 1, 0, &size);
    HANDLE handles[] = {null, writeEnd};
    UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles,
                              nullptr, nullptr);

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = null;
    si.StartupInfo.hStdOutput = writeEnd;
    si.StartupInfo.hStdError = writeEnd;
    si.lpAttributeList = list;

    std::wstring line = quote(*program);
    for (std::size_t i = 1; i < command.size(); ++i) line += L" " + quote(wide(command[i]));
    std::wstring block = environmentWith(env);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);

    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                                   CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | CREATE_SUSPENDED |
                                       EXTENDED_STARTUPINFO_PRESENT,
                                   block.data(), dir.wstring().c_str(), &si.StartupInfo, &pi);
    if (!ok) result.error = lastError();
    DeleteProcThreadAttributeList(list);
    CloseHandle(writeEnd);
    CloseHandle(null);
    if (!ok) {
        CloseHandle(readEnd);
        CloseHandle(job);
        return result;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    std::optional<Listed> listed(job);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    result.started = true;

    std::thread reader([&] {
        LineSplitter lines(onLine);
        std::vector<char> buf(65536);
        DWORD n = 0;
        while (ReadFile(readEnd, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) && n > 0)
            lines.add(buf.data(), n);
        lines.finish();
        result.unfinished = lines.unfinished();
    });
    const DWORD wait = WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeoutSeconds * 1000));
    result.timedOut = wait == WAIT_TIMEOUT;
    DWORD code = 0;
    if (!result.timedOut) GetExitCodeProcess(pi.hProcess, &code);
    TerminateJobObject(job, 1);  // whatever the game left behind
    reader.join();
    CloseHandle(readEnd);
    CloseHandle(pi.hProcess);
    listed.reset();
    CloseHandle(job);
    result.exitCode = result.timedOut ? -1 : static_cast<int>(code);
    return result;
}

#endif

}  // namespace rsfr
