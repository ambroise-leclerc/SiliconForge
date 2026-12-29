// The sessions of the service (ADR 0012, decision 3, #93): their identifiers, the sessions handed out and never opened,
// the directories of the opened ones and their purge. The pages of /s/<id>/ are tested by tests/ui/sessions.spec.js.

#include "../../apps/siliconforge/DesignFile.hpp"
#include "../../apps/siliconforge/SessionStore.hpp"

#include <siliconforge/mcu/Registry.hpp>
#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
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

// The state a session saves in its directory (ADR 0012, decision 6, #94). The bridge that writes it and the emulation
// started again from it are tested by tests/integration/WebBridgeTests.cpp and tests/ui/sessions-restore.spec.js.

namespace {

void write(const fs::path& file, std::string_view text) {
    std::ofstream{file, std::ios::binary | std::ios::trunc} << text;
}

session::State fullState() {
    session::State state;
    state.mcu        = session::SavedMcu{"atmega328p", {}};
    state.circuit    = session::SavedCircuit{nlohmann::json{{"chip", {{"mcu", "atmega328p"}}}, {"components", nlohmann::json::array()}}, "custom"};
    state.firmware   = session::SavedFirmware{"blink.hex", {':', '0', '0', '0', '0', '0', '0', '0', '1', 'F', 'F', '\n'}};
    state.speed      = 0.5;
    state.running    = false;
    state.components = {{"pot-a0", {{"position", 0.25}}}};
    state.page       = {{"instruments", {{"mode", "scope"}}}};
    return state;
}

}  // namespace

const Scenario aSavedStateIsReadBack{"The state a session saves is read back as it was written", {"app", "session", "persistence"}, [] {
    Directory directory;
    fs::create_directories(directory.path);
    session::Writer writer{directory.path, "2026-11-29T10:00:00Z"};
    require(writer.save(fullState()));
    const auto read = session::read(directory.path);
    check(read.saved);
    check(read.warnings.empty());
    checkEqual(read.created, "2026-11-29T10:00:00Z");
    checkEqual(read.state.mcu->catalog.value_or(""), "atmega328p");
    checkEqual(read.state.circuit->name, "custom");
    checkEqual(read.state.circuit->description, fullState().circuit->description);
    checkEqual(read.state.firmware->name, "blink.hex");
    checkEqual(read.state.firmware->bytes, fullState().firmware->bytes);
    check(fs::is_regular_file(directory.path / ".session" / "firmware.hex"));
    checkEqual(read.state.speed.value_or(0), 0.5);
    checkEqual(read.state.running.value_or(true), false);
    checkEqual(read.state.components, fullState().components);
    checkEqual(read.state.page, fullState().page);
    check(!fs::exists(directory.path / "session.json.tmp"));

    // Another HEX goes to the other place of its kind, even for a writer made again on the same directory: the file
    // the state on the disk names is never written over before the new state replaces it.
    {
        auto newer     = fullState();
        newer.firmware = session::SavedFirmware{"counter.hex", {':', '0', '0', '\n'}};
        session::Writer again{directory.path, "2026-11-29T10:00:00Z"};
        require(again.save(newer));
        check(fs::is_regular_file(directory.path / ".session" / "firmware-2.hex"));
        check(!fs::exists(directory.path / ".session" / "firmware.hex"));
        checkEqual(session::read(directory.path).state.firmware->name, "counter.hex");
        require(again.save(fullState()));
        check(fs::is_regular_file(directory.path / ".session" / "firmware.hex"));
        check(!fs::exists(directory.path / ".session" / "firmware-2.hex"));
        checkEqual(session::read(directory.path).state.firmware->bytes, fullState().firmware->bytes);
    }

    // A description of its own and an ELF image take the files of their kind; the files no longer named go.
    auto other     = fullState();
    other.mcu      = session::SavedMcu{std::nullopt, R"({"name": "custom"})"};
    other.firmware = session::SavedFirmware{"app.elf", {0x7F, 'E', 'L', 'F', 1, 2, 3}};
    require(writer.save(other));
    check(!fs::exists(directory.path / ".session" / "firmware.hex"));
    check(fs::is_regular_file(directory.path / ".session" / "firmware.elf"));
    const auto again = session::read(directory.path);
    check(again.warnings.empty());
    check(!again.state.mcu->catalog);
    checkEqual(again.state.mcu->description, R"({"name": "custom"})");
    checkEqual(again.state.firmware->bytes, other.firmware->bytes);

    // No firmware at all is saved as such: the session does not take that of a new session.
    other.mcu      = session::SavedMcu{"atmega328p", {}};
    other.firmware = session::SavedFirmware{};
    require(writer.save(other));
    check(!fs::exists(directory.path / ".session" / "firmware.elf"));
    check(!fs::exists(directory.path / ".session" / "mcu.json"));
    const auto none = session::read(directory.path);
    require(none.state.firmware.has_value());
    check(none.state.firmware->bytes.empty());
}};

const Scenario theDesignOfAnFpgaIsKeptWithItsSession{"The design of an FPGA is kept with its session, in a file of its own kind", {"app", "session", "persistence", "fpga"}, [] {
    Directory directory;
    fs::create_directories(directory.path);
    const std::string netlist     = R"({"modules": {"top": {"ports": {"in": {"direction": "input", "bits": [2]}, "out": {"direction": "output", "bits": [2]}}}}})";
    const std::string constraints = "IO_LOC \"in\" 13;\nIO_LOC \"out\" 14;\n";
    auto              state       = fullState();
    state.mcu                     = session::SavedMcu{"gw1nsr-4c", {}};
    state.firmware                = session::SavedFirmware{"through.json", design::pack(netlist, constraints)};
    check(state.firmware->design());
    check(!state.firmware->elf());
    check(!fullState().firmware->design());  // An Intel HEX text is not one
    session::Writer writer{directory.path, "2026-12-29T00:00:00Z"};
    require(writer.save(state));
    check(fs::is_regular_file(directory.path / ".session" / "design.json"));
    check(!fs::exists(directory.path / ".session" / "firmware.hex"));

    const auto read = session::read(directory.path);
    check(read.warnings.empty());
    checkEqual(read.state.mcu->catalog.value_or(""), "gw1nsr-4c");
    checkEqual(read.state.firmware->name, "through.json");
    require(read.state.firmware->design());
    const auto files = design::unpack(read.state.firmware->bytes);
    require(files.has_value());
    checkEqual(files->netlist, netlist);
    checkEqual(files->constraints, constraints);

    // What was kept configures the chip the session comes back to.
    auto chip = siliconforge::mcu::createDevice(*read.state.mcu->catalog);
    require(chip != nullptr);
    require(design::configure(*chip, files->netlist, files->constraints).has_value());
    check(chip->pin("IOB4B")->isOutput());
    // On a microcontroller it is refused, and said to be so; a document that is not a design gives nothing.
    auto       avr     = siliconforge::mcu::createDevice("atmega328p");
    const auto refused = design::configure(*avr, files->netlist, files->constraints);
    require(!refused);
    check(refused.error().notAnFpga);
    const std::string other = R"({"name": "not a design"})";
    check(!design::unpack(std::vector<std::uint8_t>{other.begin(), other.end()}));

    // A firmware saved after it takes the place of its own kind, and the design file goes.
    require(writer.save(fullState()));
    check(!fs::exists(directory.path / ".session" / "design.json"));
    check(fs::is_regular_file(directory.path / ".session" / "firmware.hex"));
}};

const Scenario aDamagedStateNeverPreventsTheSessionFromOpening{"A damaged or older saved state opens the session with what could be read, and says so",
                                                              {"app", "session", "persistence"}, [] {
    Directory directory;
    fs::create_directories(directory.path);
    const auto state = directory.path / "session.json";
    given("no state at all", [&] {
        const auto read = session::read(directory.path);
        check(!read.saved);
        check(read.warnings.empty());
    });
    given("a state that is not JSON, or not an object", [&] {
        for (const auto* text : {"{\"format\": 2, \"saved\": ", "[1, 2]", ""}) {
            write(state, text);
            const auto read = session::read(directory.path);
            check(!read.saved);
            requireEqual(read.warnings.size(), 1);
            check(read.warnings[0].contains("damaged"));
        }
    });
    given("a state without a format", [&] {
        write(state, R"({"saved": "2026-11-29T10:00:00Z", "speed": 0.5})");
        const auto read = session::read(directory.path);
        check(!read.saved);
        requireEqual(read.warnings.size(), 1);
        check(!read.state.speed);
    });
    given("a state of format 1, written by the sessions of #93", [&] {
        write(state, R"({"format": 1, "created": "2026-11-20T08:00:00Z"})");
        const auto read = session::read(directory.path);
        check(!read.saved);
        checkEqual(read.created, "2026-11-20T08:00:00Z");  // Kept by the next save.
        requireEqual(read.warnings.size(), 1);
        check(read.warnings[0].contains("earlier version"));
    });
    given("a state of a later format", [&] {
        write(state, R"({"format": 9, "created": "2026-11-20T08:00:00Z", "saved": "x", "speed": 0.5, "hologram": {}})");
        const auto read = session::read(directory.path);
        check(read.saved);
        checkEqual(read.state.speed.value_or(0), 0.5);  // What this version knows is read.
        requireEqual(read.warnings.size(), 1);
        check(read.warnings[0].contains("later version"));
    });
    given("a state whose members are damaged one by one", [&] {
        write(state, R"({"format": 2, "saved": "x", "mcu": {"file": "mcu.json"}, "circuit": {"name": "c"},
                         "firmware": {"name": "f.hex", "file": "../../../etc/passwd"}, "speed": -1, "running": "yes",
                         "components": {"pot-a0": {"position": 0.75, "label": "text"}}, "page": {"probes": {"D2": 1}}})");
        const auto read = session::read(directory.path);
        check(read.saved);
        then("each one is said, and left to what a new session starts with", [&] {
            checkEqual(read.warnings.size(), 5);  // The MCU file, the circuit, the firmware, the speed, the run state.
            check(!read.state.mcu);
            check(!read.state.circuit);
            check(!read.state.firmware);  // A path out of the directory is never read.
            check(!read.state.speed);
            check(!read.state.running);
        });
        then("the others are read", [&] {
            checkEqual(read.state.components, nlohmann::json{{"pot-a0", {{"position", 0.75}}}});
            checkEqual(read.state.page.at("probes").at("D2"), 1);
        });
    });
    given("a firmware file that went missing", [&] {
        write(state, R"({"format": 2, "saved": "x", "firmware": {"name": "f.hex", "file": "firmware.hex"}, "speed": 0.5})");
        const auto read = session::read(directory.path);
        requireEqual(read.warnings.size(), 1);
        check(read.warnings[0].contains("firmware"));
        check(!read.state.firmware);
        checkEqual(read.state.speed.value_or(0), 0.5);
    });
}};

const Scenario aSavedSessionIsPurgedAfterItsLastSave{"A session that saved its state is purged once it has not been saved for the retention period",
                                                    {"app", "session", "persistence"}, [] {
    Directory      directory;
    session::Store store{directory.path / "sessions", {.retention = std::chrono::hours{24}}};
    const auto     id = store.create(start);
    const auto     opened = store.open(id, start);
    require(opened.has_value());
    const auto created = session::read(*opened);
    check(!created.saved);  // Opened, never saved: a new session, dated.
    check(created.warnings.empty());
    check(!created.created.empty());
    session::Writer writer{*opened, created.created};
    require(writer.save(fullState()));
    store.release(id);
    const auto now = fs::file_time_type::clock::now();
    checkEqual(store.purge(start, now), 0);  // Saved just now.
    fs::last_write_time(*opened / "session.json", now - std::chrono::hours{25});
    checkEqual(store.purge(start, now), 1);
    check(!fs::exists(*opened));
    check(!store.exists(id, start));
}};
