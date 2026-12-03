#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <mach-o/dyld.h>
extern char** environ;
#elif defined(__linux__)
#include <fcntl.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

/// The confinement of the writes of a program of the agent terminal (#173): the system refuses it, and every process it
/// starts, to create, change or remove a file outside the places of a Policy. Seatbelt (`sandbox-exec`) on macOS,
/// Landlock on Linux, nothing on Windows yet. It bounds the writes of those processes only: they read what the person
/// can read, they reach the network, and a process that was already running does for them what they ask of it.
namespace siliconforge::app::confinement {

namespace fs = std::filesystem;

/// The option of the application that runs a program confined (`siliconforge confine ... -- program arguments`).
inline constexpr std::string_view command = "confine";

/// Where a confined program may write.
struct Policy {
    std::vector<fs::path>    directories;  ///< Anything below them.
    std::vector<fs::path>    state;        ///< The same, for the directories of a client: made when they are missing.
    std::vector<fs::path>    files;        ///< These files only.
    std::vector<std::string> prefixes;     ///< Files whose path starts with one of these (macOS only: `.claude.json.tmp.1`).
};

/// Whether the writes of a program can be confined here; `reason` says why not.
struct Availability {
    bool        available{false};
    std::string reason;
};

/// The path the system will see: absolute, symbolic links resolved as far as it exists.
[[nodiscard]] inline fs::path realPath(const fs::path& path) {
    std::error_code error;
    auto            resolved = fs::weakly_canonical(fs::absolute(path, error), error);
    if (error)
        resolved = path;
    if (!resolved.has_filename() && resolved.has_relative_path())
        resolved = resolved.parent_path();  // A trailing separator.
    return resolved.lexically_normal();
}

/// Whether `directory` is `path` or one of the directories above it: letting a program write there lets it write `path`.
[[nodiscard]] inline bool covers(const fs::path& directory, const fs::path& path) {
    const auto above = realPath(directory), below = realPath(path);
    return std::mismatch(above.begin(), above.end(), below.begin(), below.end()).first == above.end();
}

#if defined(__APPLE__)

/// A string of the Seatbelt profile language.
[[nodiscard]] inline std::string profileString(std::string_view text) {
    std::string result{"\""};
    for (const char c : text) {
        if (c == '"' || c == '\\')
            result += '\\';
        result += c;
    }
    return result + '"';
}

/// The profile of `policy`. The last rule that matches wins. Beside the files, it refuses what has a program outside the
/// confinement run a command: Apple events (Terminal, Finder), Launch Services (`open`) and jobs of launchd.
[[nodiscard]] inline std::string profile(const Policy& policy) {
    std::string allowed = " (subpath \"/dev\")";
    for (const auto* list : {&policy.directories, &policy.state})
        for (const auto& directory : *list)
            allowed += " (subpath " + profileString(realPath(directory).string()) + ")";
    for (const auto& file : policy.files)
        allowed += " (literal " + profileString(realPath(file).string()) + ")";
    for (const auto& prefix : policy.prefixes) {
        const fs::path path{prefix};
        const auto     whole = (realPath(path.parent_path()) / path.filename()).string();
        std::string    pattern{"^"};
        for (const char c : whole) {
            if (std::string_view{".^$*+?()[]{}|\\"}.find(c) != std::string_view::npos)
                pattern += '\\';
            pattern += c;
        }
        // `#"..."` is a regular expression literal: only a quote would end it.
        if (pattern.find('"') == std::string::npos)
            allowed += " (regex #\"" + pattern + "\")";
    }
    return "(version 1)(allow default)(deny file-write*)(allow file-write*" + allowed +
           ")(deny appleevent-send)(deny lsopen)(deny job-creation)";
}

inline constexpr const char* sandboxExec = "/usr/bin/sandbox-exec";

/// Tried for real: a process that is already sandboxed cannot sandbox another one.
[[nodiscard]] inline Availability availability() {
    const char* argv[] = {sandboxExec, "-p", "(version 1)(allow default)", "/usr/bin/true", nullptr};
    pid_t       child  = 0;
    if (::posix_spawn(&child, sandboxExec, nullptr, nullptr, const_cast<char**>(argv), environ) != 0)
        return {false, "sandbox-exec cannot be run"};
    int status = 0;
    while (::waitpid(child, &status, 0) < 0)
        if (errno != EINTR)
            return {false, "sandbox-exec cannot be run"};
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return {false, "the system refuses to sandbox a process (is the application itself sandboxed?)"};
    return {true, {}};
}

#elif defined(__linux__)

/// The rights of Landlock that change a file. TRUNCATE came with the third version of its interface: before it, a
/// program could still empty any file, so an older kernel does not confine.
inline constexpr __u64 fileRights = LANDLOCK_ACCESS_FS_WRITE_FILE | (1ULL << 14);  // LANDLOCK_ACCESS_FS_TRUNCATE
inline constexpr __u64 directoryRights = fileRights | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                                         LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                                         LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                                         LANDLOCK_ACCESS_FS_MAKE_SYM | (1ULL << 13);  // LANDLOCK_ACCESS_FS_REFER

[[nodiscard]] inline Availability availability() {
    const auto version = ::syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (version < 0)
        return {false, std::string{"this kernel does not offer Landlock ("} + std::strerror(errno) + ")"};
    if (version < 3)
        return {false, "the Landlock of this kernel is too old (Linux 6.2 or later is needed)"};
    return {true, {}};
}

/// Confines this process and those it will start. Empty on success, else what failed.
[[nodiscard]] inline std::string restrictSelf(const Policy& policy) {
    if (const auto here = availability(); !here.available)
        return here.reason;
    landlock_ruleset_attr attributes{};
    attributes.handled_access_fs = directoryRights;
    const auto ruleset = static_cast<int>(::syscall(SYS_landlock_create_ruleset, &attributes, sizeof attributes, 0));
    if (ruleset < 0)
        return std::string{"cannot make the Landlock rules: "} + std::strerror(errno);
    std::string failure;
    const auto  allow = [&](const fs::path& path) {
        const int descriptor = ::open(realPath(path).c_str(), O_PATH | O_CLOEXEC);
        if (descriptor < 0)
            return;  // Not there: nothing to allow.
        struct stat about{};
        if (::fstat(descriptor, &about) == 0) {
            landlock_path_beneath_attr rule{};
            rule.allowed_access = S_ISDIR(about.st_mode) ? directoryRights : fileRights;
            rule.parent_fd      = descriptor;
            if (::syscall(SYS_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule, 0) != 0)
                failure = "cannot allow " + path.string() + ": " + std::strerror(errno);
        }
        ::close(descriptor);
    };
    allow("/dev");
    for (const auto* list : {&policy.directories, &policy.state, &policy.files})
        for (const auto& path : *list)
            allow(path);
    if (failure.empty() && ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
        failure = std::string{"cannot give up new privileges: "} + std::strerror(errno);
    if (failure.empty() && ::syscall(SYS_landlock_restrict_self, ruleset, 0) != 0)
        failure = std::string{"cannot apply the Landlock rules: "} + std::strerror(errno);
    ::close(ruleset);
    return failure;
}

#else

[[nodiscard]] inline Availability availability() {
    return {false, "SiliconForge cannot confine writes on this system yet"};
}

#endif

/// The path of the running application, for it to start itself as the launcher of a confined program; empty if unknown.
[[nodiscard]] inline fs::path self() {
#if defined(__APPLE__)
    std::uint32_t size = 0;
    ::_NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (::_NSGetExecutablePath(path.data(), &size) != 0)
        return {};
    return realPath(path.c_str());
#elif defined(__linux__)
    std::error_code error;
    auto            path = fs::read_symlink("/proc/self/exe", error);
    return error ? fs::path{} : path;
#else
    return {};
#endif
}

/// The command line that runs `argv` confined to `policy`, through `launcher` (this application).
[[nodiscard]] inline std::vector<std::string> wrap(const fs::path& launcher, const Policy& policy, const std::vector<std::string>& argv) {
    std::vector<std::string> result{launcher.string(), std::string{command}};
    const auto               add = [&](const char* option, const std::string& value) {
        result.emplace_back(option);
        result.push_back(value);
    };
    for (const auto& path : policy.directories)
        add("--write", path.string());
    for (const auto& path : policy.state)
        add("--state", path.string());
    for (const auto& path : policy.files)
        add("--file", path.string());
    for (const auto& prefix : policy.prefixes)
        add("--prefix", prefix);
    result.emplace_back("--");
    result.insert(result.end(), argv.begin(), argv.end());
    return result;
}

/// `siliconforge confine [--write dir] [--state dir] [--file path] [--prefix path] -- program arguments`, `arguments`
/// being what follows `confine`. Becomes the program, confined; returns only when it cannot, and never runs it
/// unconfined.
inline int main(int argc, char** argv) {
    constexpr int refused = 126;
    Policy        policy;
    int           i = 0;
    for (; i < argc && std::string_view{argv[i]} != "--"; i += 2) {
        const std::string_view option{argv[i]};
        if (i + 1 >= argc || (option != "--write" && option != "--state" && option != "--file" && option != "--prefix")) {
            std::fprintf(stderr, "siliconforge confine: unexpected argument %s\n", argv[i]);
            return refused;
        }
        if (option == "--write")
            policy.directories.emplace_back(argv[i + 1]);
        else if (option == "--state")
            policy.state.emplace_back(argv[i + 1]);
        else if (option == "--file")
            policy.files.emplace_back(argv[i + 1]);
        else
            policy.prefixes.emplace_back(argv[i + 1]);
    }
    if (i + 1 >= argc) {
        std::fprintf(stderr, "usage: siliconforge confine [--write dir]... -- program [arguments]\n");
        return refused;
    }
    char** program = argv + i + 1;
    for (const auto& directory : policy.state) {
        std::error_code ignored;
        fs::create_directories(directory, ignored);
    }
#if defined(__APPLE__)
    const auto        rules = profile(policy);
    std::vector<char*> run{const_cast<char*>(sandboxExec), const_cast<char*>("-p"), const_cast<char*>(rules.c_str())};
    for (char** argument = program; argument < argv + argc; ++argument)
        run.push_back(*argument);
    run.push_back(nullptr);
    ::execv(sandboxExec, run.data());
    std::fprintf(stderr, "siliconforge confine: cannot run %s: %s\n", sandboxExec, std::strerror(errno));
#elif defined(__linux__)
    if (const auto failure = restrictSelf(policy); !failure.empty()) {
        std::fprintf(stderr, "siliconforge confine: %s\n", failure.c_str());
        return refused;
    }
    std::vector<char*> run{program, argv + argc};
    run.push_back(nullptr);
    ::execvp(run.front(), run.data());
    std::fprintf(stderr, "siliconforge confine: cannot run %s: %s\n", *program, std::strerror(errno));
#else
    std::fprintf(stderr, "siliconforge confine: %s; %s was not run\n", availability().reason.c_str(), *program);
#endif
    return refused;
}

}  // namespace siliconforge::app::confinement
