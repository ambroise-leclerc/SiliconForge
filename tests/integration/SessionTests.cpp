// The sessions of the service (ADR 0012, decision 3, #93): their identifiers, the sessions handed out and never opened,
// the directories of the opened ones and their purge. The pages of /s/<id>/ are tested by tests/ui/sessions.spec.js.

#include "../../apps/siliconforge/SessionStore.hpp"

#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <filesystem>
#include <format>
#include <random>
#include <set>
#include <string>

using namespace webfront::bdd;
using namespace siliconforge::app;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

struct Directory {
    Directory() : path{fs::weakly_canonical(fs::temp_directory_path()) / std::format("siliconforge-sessions-{:x}", std::random_device{}())} {}
    ~Directory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    Directory(const Directory&)            = delete;
    Directory& operator=(const Directory&) = delete;
    fs::path path;
};

const auto start = session::Store::Clock::now();

}  // namespace

const Scenario identifiersAreRandomBase32{"A session identifier is 128 random bits in lower-case base32", {"app", "session"}, [] {
    std::set<std::string> seen;
    for (int i = 0; i < 1000; ++i) {
        const auto id = session::newId();
        checkEqual(id.size(), 26);
        check(session::wellFormed(id));
        seen.insert(id);
    }
    checkEqual(seen.size(), 1000);  // 128 bits: a collision here would mean a broken generator.
    check(!session::wellFormed(""));
    check(!session::wellFormed("ABCDEFGHIJKLMNOPQRSTUVWXYZ"));  // The case is part of the form: the server writes lower case.
    check(!session::wellFormed("abcdefghijklmnopqrstuvwxy1"));  // 1 is not in the alphabet.
    check(!session::wellFormed("abcdefghijklmnopqrstuvwxyz2"));
    check(!session::wellFormed("../../../../../etc/passwd00"));
}};

const Scenario aSessionWaitsInMemoryUntilItsFirstPage{"A session handed out waits in memory until its first page opens it", {"app", "session"}, [] {
    given("a store", [] {
        Directory      directory;
        session::Store store{directory.path / "sessions"};
        when("a session is handed out", [&] {
            const auto id = store.create(start);
            then("it exists, but nothing is written", [&] {
                check(store.exists(id, start));
                checkEqual(store.pendingCount(), 1);
                checkEqual(store.storedCount(), 0);
                check(!fs::exists(store.path(id)));
            });
            then("an identifier the server never made does not exist, even well formed", [&] {
                check(!store.exists(session::newId(), start));
                check(!store.exists("..", start));
                checkEqual(store.open(session::newId(), start).error(), session::Refusal::unknown);
            });
            then("opening it makes its directory, seeded with the examples, and dates it", [&] {
                const auto opened = store.open(id, start + 1s);
                require(opened.has_value());
                checkEqual(*opened, store.path(id));
                check(fs::is_regular_file(*opened / "session.json"));
                check(fs::is_regular_file(*opened / "scenarios" / "pwm-setpoint.json"));
                check(fs::is_regular_file(*opened / "src" / "blink.c"));
                checkEqual(store.pendingCount(), 0);
                checkEqual(store.storedCount(), 1);
                check(store.exists(id, start + 1h));  // On disk now: it no longer expires with the waiting ones.
                andThen("it opens again, as it is", [&] {
                    store.release(id);
                    check(store.open(id, start + 2h).has_value());
                    checkEqual(store.storedCount(), 1);
                });
            });
        });
    });
}};

const Scenario theWaitingSessionsAreBounded{"The waiting sessions are bounded in number and in time", {"app", "session"}, [] {
    Directory      directory;
    session::Store store{directory.path / "sessions", {.maxPending = 3, .pendingLife = 10min}};
    const auto     first = store.create(start);
    const auto     second = store.create(start + 1s);
    const auto     third  = store.create(start + 2s);
    const auto     fourth = store.create(start + 3s);
    checkEqual(store.pendingCount(), 3);
    check(!store.exists(first, start + 3s));  // The one that waited longest is forgotten.
    check(store.exists(second, start + 3s));
    check(store.exists(fourth, start + 3s));
    check(!store.exists(second, start + 1s + 10min));  // Ten minutes without a page.
    check(store.exists(third, start + 1s + 10min));
    checkEqual(store.open(second, start + 1s + 10min).error(), session::Refusal::unknown);
    check(store.waiting(third, start + 1s + 10min));
    check(!store.waiting(first, start + 3s));
}};

const Scenario theStoredSessionsAreBounded{"Beyond the stored sessions it may keep, a new session is refused and the others stay", {"app", "session"}, [] {
    Directory      directory;
    session::Store store{directory.path / "sessions", {.maxStored = 2}};
    const auto     a = store.create(start);
    const auto     b = store.create(start);
    const auto     c = store.create(start);
    require(store.open(a, start).has_value());
    require(store.open(b, start).has_value());
    checkEqual(store.open(c, start).error(), session::Refusal::full);
    check(store.exists(c, start));  // Still waiting: it opens once there is room.
    check(store.open(a, start).has_value());
    andThen("a store made again counts the sessions on disk", [&] {
        session::Store again{directory.path / "sessions", {.maxStored = 2}};
        checkEqual(again.storedCount(), 2);
    });
}};

const Scenario unusedSessionsArePurged{"A session unused for the retention period is purged, unless it is in use", {"app", "session"}, [] {
    Directory      directory;
    session::Store store{directory.path / "sessions", {.retention = std::chrono::hours{24 * 30}}};
    const auto     old    = store.create(start);
    const auto     recent = store.create(start);
    const auto     busy   = store.create(start);
    for (const auto& id : {old, recent, busy})
        require(store.open(id, start).has_value());
    store.release(old);
    store.release(recent);
    const auto now = fs::file_time_type::clock::now();
    fs::last_write_time(store.path(old) / "session.json", now - std::chrono::hours{24 * 31});
    fs::last_write_time(store.path(recent) / "session.json", now - std::chrono::hours{24 * 29});
    fs::last_write_time(store.path(busy) / "session.json", now - std::chrono::hours{24 * 365});
    fs::create_directories(directory.path / "sessions" / "not-a-session");

    checkEqual(store.purge(start, now), 1);
    check(!fs::exists(store.path(old)));
    check(!store.exists(old, start));
    check(fs::exists(store.path(recent)));
    check(fs::exists(store.path(busy)));  // Its emulation runs: its date is that of its opening, written back on release.
    check(fs::exists(directory.path / "sessions" / "not-a-session"));  // Not a session: never touched.
    checkEqual(store.storedCount(), 2);
    andThen("a session opened twice stays in use until both openings are released", [&] {
        require(store.open(recent, start).has_value());  // Reopened before its previous emulation was released.
        require(store.open(recent, start).has_value());
        store.release(recent);
        fs::last_write_time(store.path(recent) / "session.json", now - std::chrono::hours{24 * 365});
        checkEqual(store.purge(start, now), 0);
        store.release(recent);
        fs::last_write_time(store.path(recent) / "session.json", now - std::chrono::hours{24 * 365});
        checkEqual(store.purge(start, now), 1);
    });
    andThen("a released session is dated again", [&] {
        store.release(busy);
        check(fs::last_write_time(store.path(busy) / "session.json") > now - 1h);
        checkEqual(store.purge(start, now), 0);
    });
}};
