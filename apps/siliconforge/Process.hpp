#pragma once

#include "Terminal.hpp"

#include <array>
#include <chrono>
#include <functional>
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

/// A command of a project run to its end (ADR 0014, decision 7, #346): one line, given to the shell of the system (the
/// command interpreter on Windows, `sh` elsewhere) in a directory, with an environment, a time limit and a limit on
/// what is kept of its output. Both of its streams are read as one text. It has no input, and the processes it started
/// are ended with it: all of them on Windows (a job holds them), those of its process group elsewhere (a descendant
/// that makes a session or a group of its own, as `setsid` does, is not followed).
///
/// A program that was found is run by run(), by its path and with its arguments as they are: no shell reads them, so
/// that nothing in a path is expanded and no other program of that name is found first.
///
/// Only the workstation runs commands: the service has no function that reaches this (Capabilities::build).
namespace siliconforge::app::process {

struct Result {
    bool        started{false};    ///< False when the shell itself could not be started
    bool        timedOut{false};   ///< Ended by the time limit: `exitCode` then means nothing
    bool        stopped{false};    ///< Ended because it was asked to stop: `exitCode` then means nothing either
    int         exitCode{-1};      ///< As the command ended; 128 + the number of the signal that ended it
    std::string output;            ///< Both streams, in the order they were written, cut at the limit
    bool        truncated{false};  ///< The command wrote more than the limit
};

namespace detail {
/// What is started: the shell with a line it reads (`program` empty), or a program with its arguments.
struct Start {
    std::string              line;       ///< For the shell: the command, UTF-8
    std::filesystem::path    program;    ///< Else: the program...
    std::vector<std::string> arguments;  ///< ...and its arguments, UTF-8
};

#if defined(_WIN32)
/// An argument as the C runtime of a program reads its command line: between quotes, a quote and the backslashes
/// before it escaped.
[[nodiscard]] inline std::wstring quoted(const std::wstring& argument) {
    std::wstring result{L'"'};
    std::size_t  backslashes = 0;
    for (const auto c : argument) {
        if (c == L'\\') {
            ++backslashes;
        } else {
            if (c == L'"')
                result.append(backslashes + 1, L'\\');
            backslashes = 0;
        }
        result.push_back(c);
    }
    result.append(backslashes, L'\\');
    result.push_back(L'"');
    return result;
}
#endif

/// `stop`, when given, is asked every few milliseconds whether what was started is to end before its time: once it
/// says so, the command is ended with all it started, as its time limit ends it.
[[nodiscard]] inline Result start(const Start& what, const std::filesystem::path& directory, const std::map<std::string, std::string>& environment,
                                  std::chrono::milliseconds timeout, std::size_t limit, const std::function<bool()>& stop = {}) {
    Result     result;
    const auto keep = [&](const char* bytes, std::size_t count) {
        const auto room = limit > result.output.size() ? limit - result.output.size() : std::size_t{0};
        result.output.append(bytes, std::min(count, room));
        result.truncated = result.truncated || count > room;
    };
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool       asked    = false;  // To stop
    const auto over     = [&] {
        if (!asked && stop && stop())
            asked = true;
        return asked || std::chrono::steady_clock::now() >= deadline;
    };
#if defined(_WIN32)
    // The command is UTF-8; the environment was read in the code page of the system, as its narrow strings are.
    const auto widen = [](const std::string& text, UINT encoding) {
        const auto   size = ::MultiByteToWideChar(encoding, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring converted(static_cast<std::size_t>(size), L'\0');
        ::MultiByteToWideChar(encoding, 0, text.data(), static_cast<int>(text.size()), converted.data(), size);
        return converted;
    };
    const auto wide   = [&](const std::string& text) { return widen(text, CP_UTF8); };
    const auto system = [&](const std::string& text) { return widen(text, CP_ACP); };
    struct Handle {
        HANDLE value{nullptr};
        ~Handle() { close(); }
        void close() {
            if (value && value != INVALID_HANDLE_VALUE)
                ::CloseHandle(value);
            value = nullptr;
        }
    };
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle              read, write, input, job, child, thread;
    if (!::CreatePipe(&read.value, &write.value, &inherited, 0) || !::SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0))
        return result;
    input.value = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr);
    job.value   = ::CreateJobObjectW(nullptr, nullptr);
    if (input.value == INVALID_HANDLE_VALUE || !job.value)
        return result;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    ::SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    // Only the handles of this command go to its child: another one running meanwhile must not keep this pipe open.
    HANDLE handles[] = {input.value, write.value};
    SIZE_T size      = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> storage(size);
    auto*             attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!::InitializeProcThreadAttributeList(attributes, 1, 0, &size))
        return result;
    ::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles, nullptr, nullptr);

    std::wstring block;
    for (const auto& [name, value] : environment)
        block += system(name + "=" + value) + L'\0';
    block += L'\0';
    const auto   comspec = terminal::findVariable(environment, "COMSPEC");
    // A batch script (the shim some installations put in the PATH) is no executable: the interpreter runs it.
    const auto   extension = terminal::variableName(what.program.extension().string());
    const bool   script    = extension == ".CMD" || extension == ".BAT";
    std::wstring line;
    if (what.program.empty()) {
        // /s with the whole line between quotes: the interpreter takes it as it is written, quotes included.
        line = L"\"" + (comspec ? system(*comspec) : std::wstring{L"C:\\Windows\\System32\\cmd.exe"}) + L"\" /d /s /c \"" + wide(what.line) + L"\"";
    } else if (script) {
        // A script is read by the interpreter, named by its whole path between quotes: nothing is looked for. What the
        // interpreter would read in an argument (a quote, a variable, a redirection), and what it would cut it at (a
        // blank), is refused rather than escaped: the argument would not reach the script as it is.
        for (const auto& argument : what.arguments)
            if (argument.empty() || argument.find_first_of("\"%^&|<>!() \t\r\n,;=") != std::string::npos)
                return result;
        line = L"\"" + (comspec ? system(*comspec) : std::wstring{L"C:\\Windows\\System32\\cmd.exe"}) + L"\" /d /s /c \"\"" + what.program.wstring() + L"\"";
        for (const auto& argument : what.arguments)
            line += L" " + wide(argument);
        line += L"\"";
    } else {
        line = quoted(what.program.wstring());
        for (const auto& argument : what.arguments)
            line += L" " + quoted(wide(argument));
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb         = sizeof startup;
    startup.StartupInfo.dwFlags    = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput  = input.value;
    startup.StartupInfo.hStdOutput = write.value;
    startup.StartupInfo.hStdError  = write.value;
    startup.lpAttributeList        = attributes;
    PROCESS_INFORMATION information{};
    // A program is named by its path: nothing is looked for, in the directory or in the PATH.
    const auto          created = ::CreateProcessW(what.program.empty() || script ? nullptr : what.program.c_str(), line.data(), nullptr, nullptr, TRUE,
                                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, block.data(),
                                                   directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &information);
    ::DeleteProcThreadAttributeList(attributes);
    if (!created)
        return result;
    child.value  = information.hProcess;
    thread.value = information.hThread;
    // Held in a job, so that what it starts ends with it. A command that cannot be held is not run: it could outlive
    // its time limit.
    if (!::AssignProcessToJobObject(job.value, child.value)) {
        ::TerminateProcess(child.value, 1);
        return result;
    }
    result.started = true;
    ::ResumeThread(thread.value);
    write.close();

    bool ended = false;
    for (;;) {
        // Looked at before the pipe: what an exited process wrote is then all there.
        const bool exited    = ::WaitForSingleObject(child.value, 0) == WAIT_OBJECT_0;
        DWORD      available = 0;
        while (::PeekNamedPipe(read.value, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            std::array<char, 4096> buffer{};
            DWORD                  count = 0;
            if (!::ReadFile(read.value, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr) || count == 0)
                break;
            keep(buffer.data(), count);
            if (over())
                break;
        }
        if (exited) {
            ended = true;
            break;
        }
        if (over())
            break;
        ::WaitForSingleObject(child.value, 10);
    }
    DWORD code = 0;
    if (ended && ::GetExitCodeProcess(child.value, &code))
        result.exitCode = static_cast<int>(code);
    result.stopped  = !ended && asked;
    result.timedOut = !ended && !asked;
    ::TerminateJobObject(job.value, 1);  // Whatever it left running
    return result;
#else
    int pipes[2];
#if defined(__linux__)
    if (::pipe2(pipes, O_CLOEXEC) != 0)
        return result;
#else
    if (::pipe(pipes) != 0)
        return result;
    ::fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(pipes[1], F_SETFD, FD_CLOEXEC);
#endif
    std::vector<std::string> variables;
    for (const auto& [name, value] : environment)
        variables.push_back(name + "=" + value);
    std::vector<char*> envp;
    for (auto& variable : variables)
        envp.push_back(variable.data());
    envp.push_back(nullptr);
    std::string              program = what.program.empty() ? std::string{"/bin/sh"} : what.program.string();
    std::vector<std::string> arguments = what.program.empty() ? std::vector<std::string>{"-c", what.line} : what.arguments;
    std::vector<char*>       argv{program.data()};
    for (auto& argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 1);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 2);
    if (!directory.empty()) {
#if defined(__APPLE__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"  // macOS 26 names it without _np; older ones only with.
#endif
        ::posix_spawn_file_actions_addchdir_np(&actions, directory.c_str());
#if defined(__APPLE__)
#pragma GCC diagnostic pop
#endif
    }
    posix_spawnattr_t attributes;
    ::posix_spawnattr_init(&attributes);
    short flags = POSIX_SPAWN_SETPGROUP;  // A group of its own, ended as a whole.
#if defined(__APPLE__)
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;  // No pipe2: only the descriptors of the actions go to the child.
#endif
    ::posix_spawnattr_setflags(&attributes, flags);
    pid_t      child   = 0;
    const auto spawned = ::posix_spawn(&child, program.c_str(), &actions, &attributes, argv.data(), envp.data());
    ::posix_spawnattr_destroy(&attributes);
    ::posix_spawn_file_actions_destroy(&actions);
    ::close(pipes[1]);
    if (spawned != 0) {
        ::close(pipes[0]);
        return result;
    }
    result.started = true;
    bool exited    = false, open = true;
    int  status    = 0;
    // The exit of the command ends the reading, not the end of its output: a process it left behind may hold the pipe.
    for (;;) {
        if (!exited) {
            const auto reaped = ::waitpid(child, &status, WNOHANG);
            if (reaped == child)
                exited = true;
            else if (reaped < 0 && errno != EINTR)
                break;
        }
        pollfd     waited{.fd = open ? pipes[0] : -1, .events = POLLIN, .revents = 0};
        const auto ready = ::poll(&waited, 1, exited ? 0 : 10);
        if (ready > 0) {
            std::array<char, 4096> buffer{};
            const auto             count = ::read(pipes[0], buffer.data(), buffer.size());
            if (count > 0)
                keep(buffer.data(), static_cast<std::size_t>(count));
            else if (count == 0 || (count < 0 && errno != EINTR))
                open = false;
        } else if (exited && !(ready < 0 && errno == EINTR))
            break;  // Everything it wrote has been read.
        if (over())
            break;
    }
    ::kill(-child, SIGKILL);  // Whatever is left of its group.
    if (!exited)
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
        }
    ::close(pipes[0]);
    result.stopped  = !exited && asked;
    result.timedOut = !exited && !asked;
    if (exited)
        result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
    return result;
#endif
}
}  // namespace detail

/// Runs `command` in `directory`, read by the shell of the system. Whatever the outcome, what it started is ended
/// when this returns (see above for what that covers). The command is UTF-8 (it comes from a manifest); the environment
/// is as the system gave it to this process (terminal::currentEnvironment()).
[[nodiscard]] inline Result shell(const std::string& command, const std::filesystem::path& directory, const std::map<std::string, std::string>& environment,
                                  std::chrono::milliseconds timeout, std::size_t limit, const std::function<bool()>& stop = {}) {
    return detail::start({command, {}, {}}, directory, environment, timeout, limit, stop);
}

/// Runs the program at `program` with `arguments`, without a shell: the program is that file and no other, and its
/// arguments reach it as they are. On Windows a batch script (.cmd, .bat) can only be run by the interpreter: it is
/// named by its whole path, and it is not started with an argument the interpreter would read or cut (a quote, %, &, |,
/// a blank...): such an argument would not reach the script as it is.
[[nodiscard]] inline Result run(const std::filesystem::path& program, std::vector<std::string> arguments, const std::filesystem::path& directory,
                                const std::map<std::string, std::string>& environment, std::chrono::milliseconds timeout, std::size_t limit) {
    return detail::start({{}, program, std::move(arguments)}, directory, environment, timeout, limit);
}

}  // namespace siliconforge::app::process
