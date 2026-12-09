#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(__linux__)
#include <fcntl.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
extern char** environ;
#elif defined(__APPLE__)
#include <unistd.h>
#endif

/// Confinement of the writes of the Shell of the terminal to the project (#173). The clients ask the person before they
/// leave the project (Terminal.hpp, guardWith); the shell is the person's own and nothing asked anything there, so
/// the system keeps it inside: Landlock on Linux (6.2 and later), Seatbelt on macOS, nothing on Windows, which the
/// window says. Reads and execution are not limited; writes are allowed in the project, the temporary directories,
/// the terminal devices and the directories of `SILICONFORGE_TERMINAL_WRITABLE` (a PATH-style list). The limit holds for
/// every process the shell starts, and a symbolic link is judged by what it leads to.
namespace siliconforge::app::confinement {

namespace fs = std::filesystem;

/// What the system can do for the shell: `available`, or in `reason` what is missing.
struct Support {
    bool        available{false};
    std::string reason;
};

/// The name of the option by which `siliconforge` runs a program confined (Linux): `--confine-exec <project> -- <program> [argument...]`.
inline constexpr std::string_view helperOption = "--confine-exec";

/// Where the shell may write besides the project, from the person: directories separated as those of PATH.
inline constexpr std::string_view extraWritableVariable = "SILICONFORGE_TERMINAL_WRITABLE";

/// Whether the person asked to leave the shell unconfined (`SILICONFORGE_TERMINAL_UNCONFINED` set to anything but 0).
[[nodiscard]] inline bool declined(const std::map<std::string, std::string>& environment) {
    const auto found = environment.find("SILICONFORGE_TERMINAL_UNCONFINED");
    return found != environment.end() && !found->second.empty() && found->second != "0";
}

namespace detail {

[[nodiscard]] inline std::string real(const fs::path& path) {
    std::error_code error;
    auto            result = fs::weakly_canonical(path, error);
    return (error ? path : result).string();
}

/// The directories the shell may write to: the project, the temporary directories and those the person adds.
[[nodiscard]] inline std::vector<std::string> writableDirectories(const fs::path& project, const std::map<std::string, std::string>& environment) {
    std::vector<std::string> roots{real(project)};
    const auto               add = [&](const std::string& path) {
        if (!path.empty() && std::ranges::find(roots, real(path)) == roots.end())
            roots.push_back(real(path));
    };
    for (const char* temporary : {"/tmp", "/var/tmp", "/dev/shm", "/dev/pts"})
        if (std::error_code error; fs::is_directory(temporary, error))
            add(temporary);
    if (const auto found = environment.find("TMPDIR"); found != environment.end())
        add(found->second);
#if defined(__APPLE__)
    add("/private/var/folders");  // Where confstr(_CS_DARWIN_USER_TEMP_DIR) leads.
#endif
    if (const auto found = environment.find(std::string{extraWritableVariable}); found != environment.end()) {
        std::string_view rest{found->second};
        while (!rest.empty()) {
            const auto cut = rest.find(':');
            add(std::string{rest.substr(0, cut)});
            rest = cut == std::string_view::npos ? std::string_view{} : rest.substr(cut + 1);
        }
    }
    return roots;
}

/// The devices a shell writes to without being able to harm anything.
inline constexpr std::string_view devices[] = {"/dev/null", "/dev/tty", "/dev/zero", "/dev/full", "/dev/ptmx", "/dev/random", "/dev/urandom", "/dev/dtracehelper"};

#if defined(__linux__)
inline constexpr unsigned long long landlockRights = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                                                       LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                                                       LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                                                       LANDLOCK_ACCESS_FS_MAKE_SYM;

[[nodiscard]] inline int landlockVersion() {
    return static_cast<int>(::syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION));
}

/// The rights this kernel can handle among those of writing: what it does not know it does not limit.
[[nodiscard]] inline unsigned long long handledRights(int version) {
    auto rights = landlockRights;
    if (version >= 2)
        rights |= LANDLOCK_ACCESS_FS_REFER;  // Moving or linking across directories, which would otherwise escape.
    if (version >= 3)
        rights |= LANDLOCK_ACCESS_FS_TRUNCATE;
    return rights;
}
#endif

/// A Seatbelt string: quotes and backslashes escaped.
[[nodiscard]] inline std::string seatbeltString(std::string_view text) {
    std::string result{"\""};
    for (const char c : text) {
        if (c == '"' || c == '\\')
            result += '\\';
        result += c;
    }
    return result + '"';
}

/// The Seatbelt profile of a shell confined to `roots`: everything is allowed but writes, which only they allow.
[[nodiscard]] inline std::string seatbeltProfile(const std::vector<std::string>& roots) {
    std::string profile = "(version 1)(allow default)(deny file-write*)(allow file-write*";
    for (const auto& root : roots)
        profile += " (subpath " + seatbeltString(root) + ")";
    for (const auto device : devices)
        profile += " (literal " + seatbeltString(device) + ")";
    profile += R"( (regex #"^/dev/ttys[0-9]+$") (regex #"^/dev/fd/[0-9]+$"))";
    return profile + ")";
}

}  // namespace detail

/// Whether this system confines the writes of a process and its descendants.
[[nodiscard]] inline Support support() {
#if defined(__linux__)
    // Before the ABI 3 (Linux 6.2) truncate(2) escapes the limit: a file outside could be emptied.
    if (detail::landlockVersion() < 3)
        return {false, "this kernel has no Landlock of version 3 (Linux 6.2 or later, with Landlock among its security modules), which alone limits truncation"};
    return {true, {}};
#elif defined(__APPLE__)
    std::error_code error;
    if (!fs::exists("/usr/bin/sandbox-exec", error))
        return {false, "/usr/bin/sandbox-exec is missing"};
    return {true, {}};
#else
    return {false, "Windows has no such confinement for a process of the person"};
#endif
}

/// The command that runs `argv` with its writes confined to `project`: `self` is the program of this application, which
/// does it through the option `--confine-exec` where the system asks for the process to confine itself (Linux).
/// Where `support()` says no, `argv` is returned as it is.
[[nodiscard]] inline std::vector<std::string> command(std::vector<std::string> argv, const fs::path& project, const std::string& self,
                                                     [[maybe_unused]] const std::map<std::string, std::string>& environment) {
    if (!support().available || argv.empty())
        return argv;
#if defined(__linux__)
    std::vector<std::string> wrapped{self, std::string{helperOption}, detail::real(project), "--"};
    wrapped.insert(wrapped.end(), argv.begin(), argv.end());
    return wrapped;
#elif defined(__APPLE__)
    (void)self;
    std::vector<std::string> wrapped{"/usr/bin/sandbox-exec", "-p", detail::seatbeltProfile(detail::writableDirectories(project, environment))};
    wrapped.insert(wrapped.end(), argv.begin(), argv.end());
    return wrapped;
#else
    (void)project, (void)self, (void)environment;
    return argv;
#endif
}

/// The program that runs this application (what `command` is given as `self`).
[[nodiscard]] inline std::string selfProgram() {
#if defined(__linux__)
    std::error_code error;
    if (const auto path = fs::read_symlink("/proc/self/exe", error); !error)
        return path.string();
#endif
    return {};
}

/// The body of `siliconforge --confine-exec <project> -- <program> [argument...]` (Linux): limits the writes of this
/// process, then becomes the program. It never runs the program without the limit: a refusal of the system is an error.
/// `arguments` are those after the option.
inline int run(const std::vector<std::string>& arguments) {
#if defined(__linux__)
    const auto dash = std::ranges::find(arguments, std::string{"--"});
    if (arguments.empty() || dash == arguments.end() || dash == arguments.begin() || std::next(dash) == arguments.end()) {
        ::dprintf(2, "siliconforge: usage: siliconforge --confine-exec <project> -- <program> [argument...]\n");
        return 2;
    }
    std::map<std::string, std::string> environment;
    for (char** entry = environ; entry && *entry; ++entry) {
        const std::string_view text{*entry};
        if (const auto equals = text.find('='); equals != std::string_view::npos && equals > 0)
            environment.emplace(std::string{text.substr(0, equals)}, std::string{text.substr(equals + 1)});
    }
    const auto version = detail::landlockVersion();
    if (version < 1) {
        ::dprintf(2, "siliconforge: cannot confine writes: no Landlock on this kernel\n");
        return 126;
    }
    const auto             rights = detail::handledRights(version);
    landlock_ruleset_attr attribute{};
    attribute.handled_access_fs = rights;
    const int ruleset           = static_cast<int>(::syscall(SYS_landlock_create_ruleset, &attribute, sizeof(attribute.handled_access_fs), 0));
    if (ruleset < 0) {
        ::dprintf(2, "siliconforge: cannot confine writes: landlock_create_ruleset failed (errno %d)\n", errno);
        return 126;
    }
    auto roots = detail::writableDirectories(*arguments.begin(), environment);
    for (const auto device : detail::devices)
        roots.emplace_back(device);
    for (const auto& root : roots) {
        const int descriptor = ::open(root.c_str(), O_PATH | O_CLOEXEC);
        if (descriptor < 0)
            continue;  // A directory that does not exist allows nothing.
        std::error_code error;
        // Only the rights of a file go with a file (the others make the kernel refuse the rule).
        landlock_path_beneath_attr rule{};
        rule.allowed_access = fs::is_directory(root, error) ? rights : (rights & (LANDLOCK_ACCESS_FS_WRITE_FILE | (version >= 3 ? LANDLOCK_ACCESS_FS_TRUNCATE : 0ull)));
        rule.parent_fd      = descriptor;
        ::syscall(SYS_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
        ::close(descriptor);
    }
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || ::syscall(SYS_landlock_restrict_self, ruleset, 0) != 0) {
        ::dprintf(2, "siliconforge: cannot confine writes: the system refused (errno %d)\n", errno);
        return 126;
    }
    ::close(ruleset);
    std::vector<char*> argv;
    std::vector<std::string> program(std::next(dash), arguments.end());
    for (auto& word : program)
        argv.push_back(word.data());
    argv.push_back(nullptr);
    ::execvp(argv[0], argv.data());
    ::dprintf(2, "siliconforge: cannot run %s (errno %d)\n", argv[0], errno);
    return 127;
#else
    (void)arguments;
    return 2;
#endif
}

}  // namespace siliconforge::app::confinement
