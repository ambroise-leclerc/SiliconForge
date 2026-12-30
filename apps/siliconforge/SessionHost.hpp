#pragma once

#include "Capabilities.hpp"
#include "SessionState.hpp"
#include "SessionStore.hpp"
#include "Simulation.hpp"
#include "Bridge.hpp"
#include "HostOf.hpp"

#include <siliconforge/core/loader/ProgramImage.hpp>
#include <siliconforge/mcu/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include "DesignFile.hpp"

#include <nlohmann/json.hpp>
#include <webfront/WebFront.hpp>

#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

/// The sessions of `siliconforge --saas` (ADR 0012, decisions 3 and 4): one process serves them all, each in a WebFront
/// space under /s/<id>/ with its own emulation thread, its own bridge and its own working directory.
///
/// - `/` and `/new/` hand out a session and redirect to its URL (303). The session waits in memory (session::Store).
/// - The first page of /s/<id>/ creates the space; the first WebSocket of the space opens the session: its directory is
///   created and its emulation started. A robot that only follows the link costs a space without an emulation, which is
///   dropped after the life of a waiting session.
/// - Unknown identifiers get a page that offers a new session (404); beyond `maxActive` emulations, a page that says the
///   server is full (503) and tries again.
/// - A session whose last page closed is stopped after `grace`; its directory stays until the store purges it.
/// - A session saves its state in its directory (SessionState.hpp, #94): within a second of each change, and when its
///   emulation stops. Its URL then opens it again from that state, the microcontroller starting from a reset; until the
///   last save is written, a page that says so tries again.
namespace siliconforge::app {

/// What a new session starts with: what the administrator gave on the command line, read once at startup. A path never
/// comes from a browser.
struct SessionStart {
    std::optional<std::string>  mcuName;         ///< A chip of the catalog; unset when `mcuDescription` is given.
    std::string                 mcuDescription;  ///< The JSON text of --mcu-file.
    std::optional<ProgramImage> firmware;
    std::vector<std::uint8_t>   firmwareBytes;  ///< The file `firmware` was read from, which the sessions save.
    std::string                 firmwareName;
    nlohmann::json              circuit;  ///< Null for a bare board.
    std::string                 circuitName;
    double                      speed{1.0};
    Capabilities                capabilities{Capabilities::saas()};

    /// A new chip, without firmware. Throws when it cannot be made (it was made once at startup, so it can).
    [[nodiscard]] std::unique_ptr<Mcu> chip() const {
        std::unique_ptr<Mcu> made;
        if (mcuName)
            made = mcu::create(*mcuName);
        else if (auto loaded = mcu::loadJson(mcuDescription))
            made = std::move(*loaded);
        if (!made)
            throw std::runtime_error("The microcontroller of the sessions cannot be made");
        return made;
    }

    /// A new chip, with the firmware loaded.
    [[nodiscard]] std::unique_ptr<Mcu> device() const {
        auto made = chip();
        if (firmware)
            made->load(*firmware);
        return made;
    }
};

/// The bounds of the emulations in memory (ADR 0012, decision 5).
struct HostLimits {
    std::size_t          maxActive{1};       ///< Emulations at once.
    std::chrono::seconds grace{10 * 60};     ///< How long a session without a page keeps its emulation.
    std::chrono::seconds purgeEvery{3600};   ///< How often the store purges the sessions unused for too long.
};

namespace sessionpage {

/// A page of the service that is not the interface: an unknown session, a full server. `refresh` reloads it after that
/// many seconds (0: never), in place: the page is not added to the history once more.
[[nodiscard]] inline webfront::http::RouteReply html(webfront::http::Response::StatusCode status, std::string_view title, std::string_view message,
                                                     std::string_view action, unsigned refresh = 0) {
    auto text = std::format(R"(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
{}<title>SiliconForge: {}</title>
<style>
  :root {{ color-scheme: light dark; font-family: system-ui, sans-serif; }}
  body {{ margin: 0; min-height: 100vh; display: grid; place-items: center; background: Canvas; color: CanvasText; }}
  main {{ max-width: 32rem; padding: 2rem; }}
  h1 {{ font-size: 1.4rem; }}
  a {{ display: inline-block; padding: .5rem 1rem; border-radius: .4rem; background: #2f7d6d; color: #fff; text-decoration: none; }}
</style>
</head>
<body>
<main>
<h1>{}</h1>
<p id="message">{}</p>
<p>{}</p>
</main>
</body>
</html>
)",
                            refresh ? std::format("<noscript><meta http-equiv=\"refresh\" content=\"{0}\"></noscript>\n"
                                                  "<script>setTimeout(() => location.reload(), {0}000);</script>\n", refresh)
                                    : std::string{},
                            title, title, message, action);
    auto reply = webfront::http::textReply(status, std::move(text), "text/html; charset=utf-8");
    reply.headers.emplace_back("Cache-Control", "no-store");
    return reply;
}

/// Seconds after which the page of a full server tries again.
inline constexpr unsigned fullRetrySeconds = 5;

[[nodiscard]] inline webfront::http::RouteReply unknown() {
    return html(webfront::http::Response::notFound, "Unknown session", session::describe(session::Refusal::unknown),
                R"(<a id="new-session" href="/new/">Open a new session</a>)");
}

/// Seconds after which the page of a session whose emulation is still being saved tries again.
inline constexpr unsigned savingRetrySeconds = 1;

[[nodiscard]] inline webfront::http::RouteReply saving() {
    return html(webfront::http::Response::serviceUnavailable, "Saving the session", "This session is being saved as its emulation stops.",
                "This page opens it again in a moment.", savingRetrySeconds);
}

[[nodiscard]] inline webfront::http::RouteReply full() {
    return html(webfront::http::Response::serviceUnavailable, "Server full", session::describe(session::Refusal::full),
                std::format("This page tries again every {} seconds.", fullRetrySeconds), fullRetrySeconds);
}

}  // namespace sessionpage

template <typename App>
class SessionHost {
public:
    using Space = typename App::Space;
    using UI    = typename App::UI;

    /// The family of spaces: a session is /s/<id>/.
    static constexpr std::string_view prefix = "/s/";

    /// Serves the sessions of `app`, which registers nothing of its own. Construct before the server starts; destroy
    /// after it stopped (web.shutdown()) and before `app`.
    SessionHost(App& app, session::Store& store, SessionStart start, HostLimits limits)
        : app(app), store(store), start(std::move(start)), limits(limits) {
        app.spaces(std::string{prefix}, [this](std::string_view id) { return resolve(id); });
        const auto create = [this](const webfront::http::RouteRequest&) {
            return webfront::http::redirectReply(webfront::http::Response::seeOther,
                                                 std::format("{}{}/", prefix, this->store.create(session::Store::Clock::now())));
        };
        handOut = app.addRoute("/new/", create);
        // `/` alone: /index.html is still the interface outside any session, which sf.mode() sends to /new/.
        root = app.addRootRoute(create);
        // Any other page outside a session (/index.html) asks for one over its link. A session registers its own sf.mode.
        app.cppFunction("sf.mode", [] { return std::string{R"({"mode":"lobby","session":"/new/"})"}; });
        purger = std::jthread([this](std::stop_token stop) {
            std::mutex                  mutex;
            std::condition_variable_any wake;
            for (;;) {
                this->store.purge(session::Store::Clock::now());
                std::unique_lock lock{mutex};
                if (wake.wait_for(lock, stop, this->limits.purgeEvery, [] { return false; }), stop.stop_requested())
                    return;
            }
        });
    }

    SessionHost(const SessionHost&)            = delete;
    SessionHost& operator=(const SessionHost&) = delete;

    ~SessionHost() {
        purger.request_stop();
        std::vector<std::string> ids;
        for (const auto& [id, live] : sessions)
            ids.push_back(id);
        for (const auto& id : ids)
            end(sessions.find(id));
        for (auto& reaper : reapers)
            reaper.wait();
    }

    /// Emulations running now, those still stopping included.
    [[nodiscard]] std::size_t active() const { return running; }

private:
    /// A session that has a space: its emulation exists once its first page connected.
    struct Live {
        // Destroyed in the reverse order: the space first (its pages close and its functions are gone), then the bridge
        // and the emulation it observes, which end() moves out first to destroy them away from the server thread.
        std::unique_ptr<Simulation>       simulation;
        std::unique_ptr<HostOf<Space>>    host;  // The space for the bridge, which it outlives
        std::unique_ptr<Bridge>           bridge;
        std::unique_ptr<Space>            space;
        webfront::UISubscription          started;
        std::optional<webfront::TaskHandle> grace;
        session::Store::Clock::time_point created;
        bool                              waiting{false};  // Handed out and never opened when its space was made.
        bool                              refused{false};
    };

    /// Server thread: a page or a WebSocket of /s/<id>/ whose space does not exist.
    std::optional<webfront::http::RouteReply> resolve(std::string_view id) {
        const auto now = session::Store::Clock::now();
        dropUnreached(now);
        if (!store.exists(id, now))
            return sessionpage::unknown();
        if (isStopping(id))  // Its last state is not written yet: it would open from an older one.
            return sessionpage::saving();
        // No room for its emulation, or for its directory when it has none yet: the page says so and tries again.
        if (running >= limits.maxActive || (store.waiting(id, now) && store.storedCount() >= store.limits().maxStored))
            return sessionpage::full();
        auto& live   = sessions[std::string{id}];
        live.space   = std::make_unique<Space>(app, prefix, id);
        live.created = now;
        live.waiting = store.waiting(id, now);
        live.started = live.space->subscribeUIStarted([this, key = std::string{id}](UI ui) { open(key, ui); });
        live.space->onLastUIClosed([this, key = std::string{id}] { emptied(key); });
        return std::nullopt;
    }

    /// Server thread: a page of the session connected. The first one opens the session and starts its emulation.
    void open(const std::string& id, UI ui) {
        const auto found = sessions.find(id);
        if (found == sessions.end() || found->second.bridge || found->second.refused)
            return;
        auto&       live = found->second;
        const auto  now  = session::Store::Clock::now();
        std::optional<session::Refusal> refusal;
        if (running >= limits.maxActive)
            refusal = session::Refusal::full;
        else if (auto directory = store.open(id, now); !directory)
            refusal = directory.error();
        else {
            try {
                resume(live, ui, *directory);
                ++running;
            } catch (const std::exception&) {
                live.bridge.reset();
                live.host.reset();
                live.simulation.reset();
                store.release(id);
                refusal = session::Refusal::failed;
            }
        }
        if (refusal) {
            // The page asks what it may do (sf.mode): it is told why it cannot, instead of going back to the root. A full
            // server may have room later: the page tries again, like the page of a full server.
            live.refused = true;
            auto mode    = nlohmann::json{{"mode", "refused"}, {"message", session::describe(*refusal)}, {"session", "/new/"}};
            if (*refusal == session::Refusal::full)
                mode["retry"] = sessionpage::fullRetrySeconds;
            const auto text = mode.dump();
            live.space->cppFunction("sf.mode", [text] { return text; });
        }
    }

    /// Server thread: starts the emulation of a session from what its directory saved, else from `start`. What cannot be
    /// read back takes the value of a new session, and the page is told (sf.session.restore). The microcontroller starts
    /// from a reset, with its firmware loaded: there is no snapshot of the core (ADR 0012, decision 6).
    void resume(Live& live, UI ui, const std::filesystem::path& directory) {
        auto  restored = session::read(directory);
        auto& saved    = restored.state;
        auto& warnings = restored.warnings;
        const auto fallback = [&](std::string_view what, std::string_view why) {
            warnings.push_back(std::format("The saved {} cannot be used ({}): the session starts with that of a new session.", what, why));
        };
        // What is read back from the disk keeps to the limits of what a page may send, whoever wrote the files.
        const auto& allowed   = start.capabilities;
        const auto  tooLarge  = [](std::size_t size, std::size_t limit) { return limit != 0 && size > limit; };
        if (saved.mcu && !saved.mcu->catalog && tooLarge(saved.mcu->description.size(), allowed.jsonLimit)) {
            fallback("microcontroller", std::format("more than {}", byteSize(allowed.jsonLimit)));
            saved.mcu.reset();
        }
        if (saved.circuit && tooLarge(saved.circuit->description.dump().size(), allowed.jsonLimit)) {
            fallback("circuit", std::format("more than {}", byteSize(allowed.jsonLimit)));
            saved.circuit.reset();
        }
        if (saved.firmware && tooLarge(saved.firmware->bytes.size(), allowed.firmwareLimit)) {
            fallback("firmware", std::format("more than {}", byteSize(allowed.firmwareLimit)));
            saved.firmware.reset();
        }
        // The chip: a microcontroller, or a chip of another family (an FPGA) that was selected in the session.
        std::unique_ptr<core::Device> device;
        std::optional<std::string> catalog;
        std::string                mcuText;
        if (saved.mcu) {
            if (saved.mcu->catalog) {
                if ((device = mcu::createDevice(*saved.mcu->catalog)))
                    catalog = saved.mcu->catalog;
                else
                    fallback("microcontroller", "not in the catalog: " + *saved.mcu->catalog);
            } else if (auto loaded = mcu::loadDevice(saved.mcu->description)) {
                device  = std::move(*loaded);
                mcuText = saved.mcu->description;
            } else
                fallback("microcontroller", loaded.error().path + ": " + loaded.error().message);
        }
        if (!device) {
            device  = start.chip();
            catalog = start.mcuName;
            mcuText = start.mcuName ? std::string{} : start.mcuDescription;
        }
        // The firmware: the one saved, none when none was, that of a new session when it was never saved.
        std::string               firmwareName;
        std::vector<std::uint8_t> firmwareBytes;
        if (saved.firmware && saved.firmware->design()) {
            // The design an FPGA was configured with: it is configured again, on the chip the session comes back to.
            const auto files      = design::unpack(saved.firmware->bytes);
            const auto configured = files ? design::configure(*device, files->netlist, files->constraints)
                                          : std::expected<void, design::Problem>{std::unexpected(design::Problem{false, "not a design"})};
            if (configured) {
                firmwareName  = saved.firmware->name;
                firmwareBytes = saved.firmware->bytes;
            } else
                warnings.push_back(std::format("The saved design {} cannot be loaded ({}): the session starts without it.", saved.firmware->name, configured.error().message));
        } else if (saved.firmware && !saved.firmware->bytes.empty()) {
            const auto& bytes = saved.firmware->bytes;
            auto image = saved.firmware->elf() ? parseElf(bytes) : parseIntelHex(std::string_view{reinterpret_cast<const char*>(bytes.data()), bytes.size()});
            try {
                if (!image)
                    throw std::runtime_error(image.error().message);
                if (!device->processor())
                    throw std::runtime_error(std::string{device->name()} + " has no processor");
                device->processor()->load(*image);
                firmwareName  = saved.firmware->name;
                firmwareBytes = bytes;
            } catch (const std::exception& error) {
                warnings.push_back(std::format("The saved firmware {} cannot be loaded ({}): the session starts without it.", saved.firmware->name, error.what()));
            }
        } else if (!saved.firmware && start.firmware) {
            try {  // Made for the chip of a new session: another chip may refuse it, and one without a processor has no use for it.
                if (!device->processor())
                    throw std::runtime_error("no processor");
                device->processor()->load(*start.firmware);
                firmwareName  = start.firmwareName;
                firmwareBytes = start.firmwareBytes;
            } catch (const std::exception&) {
            }
        }
        // The circuit, as it was left.
        auto board       = start.circuit;
        auto circuitName = start.circuitName;
        if (saved.circuit) {
            if (saved.circuit->description.is_null()) {
                board = nullptr;
                circuitName.clear();
            } else if (auto made = circuit::Circuit::create(saved.circuit->description); !made)
                fallback("circuit", made.error().path + ": " + made.error().message);
            else {
                board       = saved.circuit->description;
                circuitName = saved.circuit->name;
            }
        }
        // Whether the circuit plugged in is the saved one, and not the one of a new session.
        const bool resumed = saved.circuit && !saved.circuit->description.is_null() && board == saved.circuit->description;
        const auto runs    = saved.running.value_or(!firmwareName.empty());
        live.simulation = std::make_unique<Simulation>(std::move(device));
        live.simulation->setSpeed(saved.speed.value_or(start.speed));
        live.host   = std::make_unique<HostOf<Space>>(*live.space);
        live.bridge = std::make_unique<Bridge>(*live.host, *live.simulation, firmwareName,
                                               catalog ? std::optional<std::string_view>{*catalog} : std::nullopt, board,
                                               circuitName, directory, start.capabilities);
        live.bridge->keepSources(std::move(mcuText), std::move(firmwareBytes));
        if (resumed)
            live.bridge->restoreDocument(*saved.circuit);
        live.bridge->restore(saved.components, saved.page, std::move(warnings), restored.saved ? "disk" : "new");
        if (runs)
            live.simulation->run();  // Before the first save, which records the run state; a bare chip may run too.
        live.bridge->persist(directory, restored.created);
        live.bridge->adopt(live.host->browser(ui));
    }

    /// Whether the emulation of a session is still stopping: its last save is not written yet.
    [[nodiscard]] bool isStopping(std::string_view id) {
        std::scoped_lock lock{stoppingMutex};
        return stopping.contains(id);
    }

    /// Server thread: the last page of the session closed. Its emulation is kept for `grace`, counted from the last
    /// closure; a session without an emulation ends at once.
    void emptied(const std::string& id) {
        const auto found = sessions.find(id);
        if (found == sessions.end())
            return;
        if (!found->second.bridge) {
            end(found);
            return;
        }
        if (found->second.grace)
            found->second.grace->requestStop();
        found->second.grace = app.spawn(endAfterGrace(id));
    }

    webfront::Task endAfterGrace(std::string id) {
        co_await app.resumeAfter(limits.grace);  // A stopped timer ends here.
        if (const auto found = sessions.find(id); found != sessions.end() && found->second.space->connectedBrowsers() == 0) {
            found->second.grace.reset();  // This very task: it is not stopped, it ends.
            end(found);
        }
    }

    /// Server thread: forgets the spaces without an emulation whose session the store forgot (beyond --max-pending, a
    /// waiting session is), so that they stay as bounded as the waiting sessions, and those older than the life of a
    /// waiting session: never reached, or refused.
    void dropUnreached(session::Store::Clock::time_point now) {
        for (auto it = sessions.begin(); it != sessions.end();) {
            const auto next = std::next(it);
            const auto& live = it->second;
            if (!live.bridge && (now - live.created >= store.limits().pendingLife || (live.waiting && !store.waiting(it->first, now))))
                end(it);
            it = next;
        }
    }

    /// Server thread: ends a session. Its space is destroyed here, where its callbacks run; its bridge and its
    /// emulation stop on a thread of their own, which then releases the session to the store.
    void end(typename std::map<std::string, Live, std::less<>>::iterator found) {
        if (found == sessions.end())
            return;
        auto simulation = std::move(found->second.simulation);
        auto bridge     = std::move(found->second.bridge);
        auto host       = std::move(found->second.host);
        auto id         = found->first;
        if (found->second.grace)
            found->second.grace->requestStop();
        sessions.erase(found);
        if (!bridge)
            return;
        std::erase_if(reapers, [](const std::future<void>& done) { return done.wait_for(std::chrono::seconds{0}) == std::future_status::ready; });
        {
            std::scoped_lock lock{stoppingMutex};
            stopping.insert(id);
        }
        reapers.push_back(std::async(std::launch::async, [this, id = std::move(id), bridge = std::move(bridge), host = std::move(host), simulation = std::move(simulation)]() mutable {
            bridge.reset();  // Saves the last state of the session.
            host.reset();
            simulation.reset();
            store.release(id);
            {
                std::scoped_lock lock{stoppingMutex};
                stopping.erase(id);
            }
            --running;  // Only now: the threads of the emulation are gone.
        }));
    }

    App&                                         app;
    session::Store&                              store;
    SessionStart                                 start;
    HostLimits                                   limits;
    std::map<std::string, Live, std::less<>>     sessions;  // Server thread only.
    std::atomic<std::size_t>                     running{0};  // Emulations, until their threads are gone.
    std::vector<std::future<void>>               reapers;     // Server thread only, then the destructor.
    std::mutex                                   stoppingMutex;
    std::set<std::string, std::less<>>           stopping;    // Sessions whose emulation is stopping and saving.
    std::optional<webfront::http::RouteTable::Registration> handOut;
    std::optional<webfront::http::RouteTable::Registration> root;
    std::jthread                                 purger;
};

}  // namespace siliconforge::app
