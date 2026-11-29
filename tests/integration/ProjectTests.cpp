// The sources of the editor (ADR 0009, #56): which files are reachable, what a save may overwrite, and the Git changes
// shown beside them. The editor in the window is tested by tests/ui/editor.spec.js.

#include "../../apps/siliconforge/Project.hpp"
#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <vector>

#if defined(__APPLE__)
#include <sys/xattr.h>
#endif

using namespace webfront::bdd;
using namespace siliconforge::app::project;
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

struct Directory {
    Directory() : path{fs::weakly_canonical(fs::temp_directory_path()) / std::format("siliconforge-project-{:x}", std::random_device{}())} {
        fs::create_directories(path);
    }
    ~Directory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    Directory(const Directory&)            = delete;
    Directory& operator=(const Directory&) = delete;
    fs::path path;
};

void put(const fs::path& file, std::string_view bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream{file, std::ios::binary | std::ios::trunc}.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string get(const fs::path& file) {
    std::ifstream in{file, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}

bool hasGit() {
    return detail::capture("git --version", 1024).has_value();
}

/// Runs a Git command in `directory`; the commits need an identity.
void git(const fs::path& directory, const std::string& arguments) {
    const auto where = detail::quoted(detail::toUtf8(directory));
    require(where);
    require(detail::capture("git -C " + *where + " -c user.name=test -c user.email=test@example.com -c commit.gpgsign=false " + arguments, 1 << 20));
}

/// The version in an answer of the project, as the page hands it back to write().
std::string versionIn(const json& answer) {
    return answer["version"].get<std::string>();
}

/// The files of a directory that look like a temporary file of a save.
std::vector<std::string> leftovers(const fs::path& directory) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator{directory})
        if (detail::isTemporary(entry.path().filename().string()))
            names.push_back(entry.path().filename().string());
    return names;
}

std::string statusOf(const json& list, std::string_view path) {
    for (const auto& file : list["files"])
        if (file["path"].get<std::string>() == path)
            return file["status"].get<std::string>();
    return "absent";
}

}  // namespace

const Scenario textIsUtf8WithoutNul{"Text is UTF-8 without NUL", {"app", "project"}, [] {
    check(isText(""));
    check(isText("int main() { return 0; }\n"));
    check(isText("déjà vu — 日本語 🙂"));
    check(!isText(std::string_view{"a\0b", 3}));
    check(!isText("\xff\xfe"));
    check(!isText("\xc3"));          // A cut sequence.
    check(!isText("\xc0\x80"));      // Overlong NUL.
    check(!isText("\xed\xa0\x80"));  // A surrogate.
}};

const Scenario lineEndingsAreToldApartAndA{"Line endings are told apart, and a version follows the content", {"app", "project"}, [] {
    checkEqual(lineEndings(""), "lf");
    checkEqual(lineEndings("a\nb\n"), "lf");
    checkEqual(lineEndings("a\r\nb\r\n"), "crlf");
    checkEqual(lineEndings("a\r\nb\n"), "mixed");
    checkEqual(lineEndings("a\rb"), "mixed");
    checkEqual(versionOf("abc"), versionOf("abc"));
    check(versionOf("abc") != versionOf("abd"));
    check(versionOf("abc") != versionOf("abc "));
}};

const Scenario theFilesOfADirectoryAreListed{"The files of a directory are listed, opened and saved", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "main.cpp", "int main() {}\n");
    put(directory.path / "src" / "pwm.cpp", "// pwm\n");
    put(directory.path / ".git" / "config", "[core]\n");  // Not a repository (no HEAD), but the folder is never offered.
    const Project project{directory.path};

    const auto list = project.list();
    checkEqual(list["name"], directory.path.filename().string());
    checkEqual(list["root"], directory.path.generic_string());  // The full path tells two projects of one name apart.
    checkEqual(list["files"].size(), 2);
    checkEqual(statusOf(list, "main.cpp"), "");
    checkEqual(statusOf(list, "src/pwm.cpp"), "");
    checkEqual(statusOf(list, ".git/config"), "absent");

    const auto opened = project.read("src/pwm.cpp");
    require(opened);
    checkEqual((*opened)["content"], "// pwm\n");
    checkEqual((*opened)["lineEndings"], "lf");

    const auto saved = project.write("src/pwm.cpp", "// pwm at 62.5 kHz\n", versionIn(*opened));
    require(saved);
    checkEqual(get(directory.path / "src" / "pwm.cpp"), "// pwm at 62.5 kHz\n");
    checkEqual((*saved)["version"], (*project.read("src/pwm.cpp"))["version"]);
    check(leftovers(directory.path / "src").empty());
}};

const Scenario onlyTheFilesOfTheProjectCan{"Only the files of the project can be named", {"app", "project"}, [] {
    Directory directory, outside;
    put(directory.path / "main.cpp", "x\n");
    put(directory.path / ".git" / "config", "x\n");
    put(outside.path / "secret.txt", "secret\n");
    const Project project{directory.path};

    for (const std::string& name : std::vector<std::string>{"", "../secret.txt", "src/../../secret.txt", "..", ".git/config", ".GIT/config", "nothing.txt", "src",
                                   (outside.path / "secret.txt").string()}) {
        const auto result = project.read(name);
        const auto note1 = info(name);
        require(!result);
        checkEqual(result.error().code, code::unknownFile);
        check(!project.write(name, "x", "0-0"));
        check(!project.diff(name));
    }
    checkEqual(get(outside.path / "secret.txt"), "secret\n");
#if !defined(_WIN32)
    fs::create_symlink(outside.path / "secret.txt", directory.path / "link.txt");
    fs::create_symlink(directory.path / ".git", directory.path / "gitlink");
    check(!project.read("link.txt"));
    check(!project.read("gitlink/config"));
    check(!project.write("link.txt", "overwritten", "0-0"));
    checkEqual(get(outside.path / "secret.txt"), "secret\n");
#endif
}};

const Scenario aSaveRefusesToOverwriteAChange{"A save refuses to overwrite a change made behind the editor's back", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "main.cpp", "one\n");
    const Project project{directory.path};
    const auto    opened = project.read("main.cpp");
    require(opened);

    put(directory.path / "main.cpp", "two, written by the agent\n");
    const auto refused = project.write("main.cpp", "one, edited\n", versionIn(*opened));
    require(!refused);
    checkEqual(refused.error().code, code::fileChanged);
    checkEqual(get(directory.path / "main.cpp"), "two, written by the agent\n");

    // The page then reads the file again, and saves on top of that version if the person says so.
    const auto current = project.read("main.cpp");
    require(current);
    checkEqual((*current)["content"], "two, written by the agent\n");
    require(project.write("main.cpp", "one, edited\n", versionIn(*current)));
    checkEqual(get(directory.path / "main.cpp"), "one, edited\n");

    // A file that is gone or turned binary is not a version to save over either.
    const auto stale = versionIn(*project.read("main.cpp"));
    put(directory.path / "main.cpp", std::string_view{"\0\1\2", 3});
    check((*project.version("main.cpp"))["version"].is_null());
    check(!project.write("main.cpp", "text", stale));
    fs::remove(directory.path / "main.cpp");
    check((*project.version("main.cpp"))["version"].is_null());
    check(!project.write("main.cpp", "text", stale));
    check(!fs::exists(directory.path / "main.cpp"));
}};

const Scenario aSaveKeepsTheLineEndingsAnd{"A save keeps the line endings and the permissions of the file", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "dos.txt", "a\r\nb\r\n");
    put(directory.path / "mixed.txt", "a\r\nb\n");
    put(directory.path / "script.sh", "#!/bin/sh\n");
    const Project project{directory.path};

    const auto dos = project.read("dos.txt");
    require(dos);
    checkEqual((*dos)["lineEndings"], "crlf");
    require(project.write("dos.txt", "a\nb\nc\n", versionIn(*dos)));  // The textarea hands over "\n" only.
    checkEqual(get(directory.path / "dos.txt"), "a\r\nb\r\nc\r\n");

    const auto mixed = project.write("mixed.txt", "a\nb\n", versionIn(*project.read("mixed.txt")));
    require(!mixed);
    checkEqual(mixed.error().code, code::notEditable);
    checkEqual(get(directory.path / "mixed.txt"), "a\r\nb\n");

#if !defined(_WIN32)
    fs::permissions(directory.path / "script.sh", fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read);
    require(project.write("script.sh", "#!/bin/sh\necho hi\n", versionIn(*project.read("script.sh"))));
    check((fs::status(directory.path / "script.sh").permissions() & fs::perms::owner_exec) != fs::perms::none);
#endif
}};

const Scenario binaryAndLargeFilesAreNotOpened{"Binary and large files are not opened", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "image.bin", std::string_view{"\x89PNG\0\0", 6});
    put(directory.path / "latin1.txt", "caf\xe9\n");
    put(directory.path / "big.txt", std::string(maxFileBytes + 1, 'x'));
    const Project project{directory.path};

    checkEqual(project.read("image.bin").error().code, code::notText);
    checkEqual(project.read("latin1.txt").error().code, code::notText);
    checkEqual(project.read("big.txt").error().code, code::tooLarge);

    put(directory.path / "small.txt", "x\n");
    const auto version = versionIn(*project.read("small.txt"));
    checkEqual(project.write("small.txt", std::string(maxFileBytes + 1, 'y'), version).error().code, code::tooLarge);
    checkEqual(project.write("small.txt", std::string_view{"a\0b", 3}, version).error().code, code::notText);
    checkEqual(get(directory.path / "small.txt"), "x\n");
}};

const Scenario theGitChangesOfTheProjectAre{"The Git changes of the project are listed and shown as a diff", {"app", "project", "git"}, [] {
    if (!hasGit())
        skip("git is not installed");
    Directory directory;
    git(directory.path, "init -q");
    put(directory.path / "main.cpp", "int main() {\n  return 0;\n}\n");
    put(directory.path / "keep.txt", "unchanged\n");
    put(directory.path / "gone.txt", "to delete\n");
    put(directory.path / "app" / "pwm.cpp", "// v1\n");
    const Project project{directory.path};

    section("before the first commit every file is new", [&] {
        const auto list = project.list();
        checkEqual(list["git"], true);
        checkEqual(statusOf(list, "main.cpp"), "?");
        const auto diff = project.diff("main.cpp");
        require(diff);
        const std::string text = (*diff)["diff"];
        check(text.contains("+++ b/main.cpp"));
        check(text.contains("+  return 0;"));
        check(text.contains("@@ -0,0 +1,3 @@"));
    });

    git(directory.path, "add -A");
    git(directory.path, "commit -q -m initial");
    put(directory.path / "main.cpp", "int main() {\n  return 1;\n}\n");
    fs::remove(directory.path / "gone.txt");
    put(directory.path / "new.cpp", "// new\n");
    put(directory.path / "no newline.txt", "last line");

    const auto list = project.list();
    checkEqual(statusOf(list, "main.cpp"), "M");
    checkEqual(statusOf(list, "gone.txt"), "D");
    checkEqual(statusOf(list, "new.cpp"), "?");
    checkEqual(statusOf(list, "keep.txt"), "");
    checkEqual(statusOf(list, "app/pwm.cpp"), "");
    check(list["files"][0]["status"] != "");  // The changes come first.

    const auto modified = project.diff("main.cpp");
    require(modified);
    const std::string text = (*modified)["diff"];
    check(text.contains("-  return 0;"));
    check(text.contains("+  return 1;"));

    checkEqual((*project.diff("keep.txt"))["diff"], "");
    check(std::string{(*project.diff("gone.txt"))["diff"]}.contains("-to delete"));
    const std::string added = (*project.diff("new.cpp"))["diff"];
    check(added.contains("+// new"));
    const std::string open = (*project.diff("no newline.txt"))["diff"];  // A name with a space: quoted for the shell.
    check(open.contains("\\ No newline at end of file"));

    section("in a folder of the repository only its files are listed, by their name in the folder", [&] {
        put(directory.path / "app" / "pwm.cpp", "// v2\n");
        const Project below{directory.path / "app"};
        const auto    inside = below.list();
        checkEqual(inside["files"].size(), 1);
        checkEqual(statusOf(inside, "pwm.cpp"), "M");
        check(std::string{(*below.diff("pwm.cpp"))["diff"]}.contains("+// v2"));
    });
}};

const Scenario readingTheGitChangesDoesNotTake{"Reading the Git changes does not take the lock of the index", {"app", "project", "git"}, [] {
    if (!hasGit())
        skip("git is not installed");
    Directory directory;
    git(directory.path, "init -q");
    put(directory.path / "a.txt", "a\n");
    git(directory.path, "add -A");
    git(directory.path, "commit -q -m initial");
    put(directory.path / "a.txt", "b\n");
    const Project project{directory.path};

    // The agent may run `git commit` at any moment: it must not meet an index.lock left by the editor.
    put(directory.path / ".git" / "index.lock", "");
    checkEqual(statusOf(project.list(), "a.txt"), "M");
    check(std::string{(*project.diff("a.txt"))["diff"]}.contains("+b"));
}};

#if !defined(_WIN32)
const Scenario aHookOfTheRepositoryConfigurationIs{"A hook of the repository configuration is not run to read the changes", {"app", "project", "git"}, [] {
    if (!hasGit())
        skip("git is not installed");
    Directory directory;
    git(directory.path, "init -q");
    put(directory.path / "a.txt", "a\n");
    git(directory.path, "add -A");
    git(directory.path, "commit -q -m initial");
    put(directory.path / "a.txt", "b\n");
    // core.fsmonitor names a program Git would run at each status: a repository from elsewhere could make it anything.
    const auto marker = directory.path.parent_path() / (directory.path.filename().string() + ".fsmonitor-ran");
    put(directory.path / "hook.sh", "#!/bin/sh\ntouch '" + marker.string() + "'\n");
    fs::permissions(directory.path / "hook.sh", fs::perms::owner_all);
    git(directory.path, "config core.fsmonitor '" + (directory.path / "hook.sh").string() + "'");
    fs::remove(marker);

    const Project project{directory.path};
    checkEqual(statusOf(project.list(), "a.txt"), "M");
    check(std::string{(*project.diff("a.txt"))["diff"]}.contains("+b"));
    check(!fs::exists(marker));
    fs::remove(marker);
}};
#endif

#if defined(__APPLE__)
const Scenario aSaveKeepsTheExtendedAttributesOf{"A save keeps the extended attributes of the file", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "tagged.txt", "a\n");
    requireEqual(::setxattr((directory.path / "tagged.txt").c_str(), "com.siliconforge.test", "kept", 4, 0, 0), 0);
    const Project project{directory.path};
    require(project.write("tagged.txt", "b\n", versionIn(*project.read("tagged.txt"))));
    checkEqual(get(directory.path / "tagged.txt"), "b\n");
    char value[8]{};
    const auto size = ::getxattr((directory.path / "tagged.txt").c_str(), "com.siliconforge.test", value, sizeof value, 0, 0);
    requireEqual(size, 4);
    checkEqual(std::string(value, 4), "kept");
}};
#endif

const Scenario aChangeMadeWhileASaveIs{"A change made while a save is under way is neither overwritten nor hidden", {"app", "project"}, [] {
    Directory directory;
    put(directory.path / "main.cpp", "one\n");
    Project project{directory.path};
    const auto opened = project.read("main.cpp");
    require(opened);

    section("the agent writes into the file", [&] {
        project.beforeReplace = [&] { put(directory.path / "main.cpp", "two, written in place\n"); };
        const auto refused = project.write("main.cpp", "one, edited\n", versionIn(*opened));
        require(!refused);
        checkEqual(refused.error().code, code::fileChanged);
        checkEqual(get(directory.path / "main.cpp"), "two, written in place\n");
    });
    section("the agent replaces the file", [&] {
        project.beforeReplace = [&] {
            put(directory.path / "new.tmp", "two, replaced\n");
            fs::rename(directory.path / "new.tmp", directory.path / "main.cpp");
        };
        const auto refused = project.write("main.cpp", "one, edited\n", versionIn(*opened));
        require(!refused);
        checkEqual(refused.error().code, code::fileChanged);
        checkEqual(get(directory.path / "main.cpp"), "two, replaced\n");
    });
    section("the agent deletes the file", [&] {
        project.beforeReplace = [&] { fs::remove(directory.path / "main.cpp"); };
        const auto refused = project.write("main.cpp", "one, edited\n", versionIn(*opened));
        require(!refused);
        checkEqual(refused.error().code, code::fileChanged);
        check(!fs::exists(directory.path / "main.cpp"));
    });
    check(leftovers(directory.path).empty());

    // Nothing changed in between: the save goes through.
    project.beforeReplace = nullptr;
    put(directory.path / "main.cpp", "one\n");
    require(project.write("main.cpp", "one, edited\n", versionIn(*project.read("main.cpp"))));
    checkEqual(get(directory.path / "main.cpp"), "one, edited\n");
}};

const Scenario aSaveNeverWritesToAFile{"A save never writes to a file that is already there", {"app", "project"}, [] {
    Directory directory, outside;
    put(directory.path / "main.cpp", "one\n");
    put(outside.path / "precious.txt", "precious\n");
    put(directory.path / "main.cpp.sf-save", "mine\n");  // The name an earlier version of the editor used.
    const Project project{directory.path};
#if !defined(_WIN32)
    // A link where a temporary name could be taken: its target is not truncated, and the link stays.
    fs::create_symlink(outside.path / "precious.txt", directory.path / ".main.cpp.sf-0000000000000000");
#endif
    require(project.write("main.cpp", "two\n", versionIn(*project.read("main.cpp"))));
    checkEqual(get(directory.path / "main.cpp"), "two\n");
    checkEqual(get(directory.path / "main.cpp.sf-save"), "mine\n");
    checkEqual(get(outside.path / "precious.txt"), "precious\n");
#if !defined(_WIN32)
    check(fs::is_symlink(directory.path / ".main.cpp.sf-0000000000000000"));
#endif

    // Several saves in a row leave nothing behind, and the temporary files are not offered as files of the project.
    for (int i = 0; i < 5; ++i)
        require(project.write("main.cpp", std::format("{}\n", i), versionIn(*project.read("main.cpp"))));
    put(directory.path / ".other.sf-0123456789abcdef", "left by a crash\n");
    const auto list = project.list();
    checkEqual(statusOf(list, ".other.sf-0123456789abcdef"), "absent");
    checkEqual(statusOf(list, "main.cpp"), "");
    checkEqual(statusOf(list, "main.cpp.sf-save"), "");  // Not a temporary name of the new kind: a file like another.
}};

const Scenario aFileRemovedFromTheIndexIs{"A file removed from the index is still a change to read", {"app", "project", "git"}, [] {
    if (!hasGit())
        skip("git is not installed");
    Directory directory;
    git(directory.path, "init -q");
    put(directory.path / "gone.txt", "to delete\n");
    put(directory.path / "keep.txt", "keep\n");
    git(directory.path, "add -A");
    git(directory.path, "commit -q -m initial");
    git(directory.path, "rm -q gone.txt");  // Gone from the disk and from the index; the last commit still has it.
    const Project project{directory.path};

    checkEqual(statusOf(project.list(), "gone.txt"), "D");
    const auto diff = project.diff("gone.txt");
    require(diff);
    check(std::string{(*diff)["diff"]}.contains("-to delete"));
    check(!project.diff("never-existed.txt"));
}};

const Scenario aSaveKeepsToTheQuotaOfTheDirectory{"A save keeps to the quota of the directory of a session", {"app", "project", "saas"}, [] {
    given("a directory of 100 bytes in two files, with a quota of 150 bytes", [&] {
        Directory directory;
        put(directory.path / "a.c", std::string(60, 'a'));
        put(directory.path / "b.c", std::string(40, 'b'));
        Project project{directory.path};
        project.quota = {.bytes = 150, .files = 0};
        const auto version = project.read("a.c")->at("version").get<std::string>();
        when("a file grows within the quota", [&] {
            const auto saved = project.write("a.c", std::string(110, 'a'), version);
            then("it is saved", [&] {
                check(saved.has_value());
                checkEqual(get(directory.path / "a.c").size(), 110);
            });
        });
        when("a file would grow beyond the quota", [&] {
            const auto saved = project.write("a.c", std::string(111, 'a'), version);
            then("it is refused with overQuota, and the file is left as it was", [&] {
                require(!saved);
                checkEqual(saved.error().code, std::string{code::overQuota});
                check(saved.error().message.contains("quota of 150 bytes"));
                checkEqual(get(directory.path / "a.c"), std::string(60, 'a'));
            });
        });
        when("a file shrinks", [&] {
            project.quota.bytes = 10;
            then("it is saved even above the quota: it frees room", [&] { check(project.write("a.c", "a", version).has_value()); });
        });
    });
    given("a directory that holds more files than its quota", [&] {
        Directory directory;
        put(directory.path / "a.c", "a");
        put(directory.path / "b.c", "b");
        Project project{directory.path};
        project.quota = {.bytes = 0, .files = 1};
        then("no save is accepted", [&] {
            const auto saved = project.write("a.c", "x", project.read("a.c")->at("version").get<std::string>());
            require(!saved);
            checkEqual(saved.error().code, std::string{code::overQuota});
            check(saved.error().message.contains("quota of 1"));
        });
    });
}};

const Scenario theDirectoryOfASessionIgnoresTheRepository{"The directory of a session is listed as it is, even inside a repository that ignores it", {"app", "project", "saas"}, [] {
    if (!hasGit())
        return;
    given("a session directory ignored by the repository around it", [&] {
        Directory directory;
        git(directory.path, "init -q");
        put(directory.path / ".gitignore", "session/\n");
        put(directory.path / "session" / "src" / "main.c", "int main() {}\n");
        Project project{directory.path / "session"};
        project.useGit = false;
        then("its files are listed, with no Git status", [&] {
            const auto list = project.list();
            checkEqual(list["git"], false);
            checkEqual(statusOf(list, "src/main.c"), "");
        });
    });
}};
