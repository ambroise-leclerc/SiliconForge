#include "../../apps/siliconforge/WebBridge.hpp"

#include <webfront/testing/Bdd.hpp>
#include <siliconforge/arch/avr/Device.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <utility>

using namespace webfront::bdd;

using namespace siliconforge;

namespace {
struct Frames {
    std::mutex mutex;
    std::condition_variable ready;
    std::vector<std::string> values;
    std::function<void()> beforeSend;

    std::vector<std::string> waitFor(std::size_t count) {
        std::unique_lock lock{mutex};
        ready.wait_for(lock, std::chrono::seconds{3}, [&] { return values.size() >= count; });
        return values;
    }
};

struct TestUI {
    std::shared_ptr<Frames> frames;
    webfront::WebLinkId id() const { return 1; }
    unsigned pendingWrites() const { return 0; }
    auto jsFunction(std::string_view) const {
        // The first argument is what the specs read; a function told more (siliconForge.onTold) keeps its first.
        return [frames = frames](const std::string& json, const auto&...) {
            if (frames->beforeSend)
                frames->beforeSend();
            std::scoped_lock lock{frames->mutex};
            frames->values.push_back(json);
            frames->ready.notify_all();
        };
    }
};

struct TestApp {
    using UI = TestUI;
    std::function<void(UI)> started;
    std::function<void(std::string)> select;
    std::function<void(std::string)> loadMcu;
    std::function<void(std::string, std::vector<std::uint8_t>)> loadFirmware;
    std::function<std::vector<std::string>()> mcus;
    std::function<std::string()> chip;
    std::function<void()> reset;
    using Signals = std::tuple<double, double, double, double, std::vector<double>, std::vector<std::uint16_t>, std::vector<float>, std::vector<std::uint8_t>>;
    std::function<void(std::string)> selectCircuit;
    std::function<void(std::string)> loadExample;
    std::function<void(std::string, std::string)> loadCircuit;
    std::function<void(std::string, std::string)> moveComponent;
    std::function<std::string(std::string)> circuitEdit;
    std::function<std::string(std::string, double)> circuitAmend;
    std::function<std::string()> circuitUndo;
    std::function<std::string()> circuitRedo;
    std::function<bool(std::string, int)> setPin;
    std::function<void(std::string, std::string, double)> setComponent;
    std::function<Signals(double, double)> signals;
    std::function<std::vector<std::string>()> circuits;
    std::function<std::string()> circuit;
    std::function<std::string()> filesList;
    std::function<std::string(std::string)> filesRead;
    std::function<std::string()> mode;
    std::function<void(double)> setSpeed;
    std::function<void(std::string)> sessionSave;
    std::function<std::string()> sessionRestore;
    std::vector<std::string> registered;  ///< Every function name, in the order of registration.
    /// Every function of string arguments whose result is nothing or a string, by name: call("sf.circuit.save", {...}).
    std::map<std::string, std::function<std::string(const std::vector<std::string>&)>, std::less<>> calls;
    std::string call(std::string_view name, const std::vector<std::string>& arguments = {}) const {
        const auto found = calls.find(name);
        if (found == calls.end())
            throw std::invalid_argument("Not registered: " + std::string{name});
        return found->second(arguments);
    }
    template <typename F, std::size_t... I>
    void remember(std::string_view name, const F& f, std::index_sequence<I...>) {
        using Result = std::invoke_result_t<const F&, decltype((void)I, std::string{})...>;
        if constexpr (std::is_void_v<Result> || std::is_convertible_v<Result, std::string>)
            calls.insert_or_assign(std::string{name}, [f](const std::vector<std::string>& arguments) -> std::string {
                (void)arguments;  // Unused by a function without arguments
                if constexpr (std::is_void_v<Result>) {
                    f(arguments.at(I)...);
                    return {};
                } else
                    return f(arguments.at(I)...);
            });
    }
    template <typename F>
    void cppFunction(std::string_view name, F f) {
        registered.emplace_back(name);
        if constexpr (std::is_invocable_v<const F&>)
            remember(name, f, std::index_sequence<>{});
        else if constexpr (std::is_invocable_v<const F&, std::string>)
            remember(name, f, std::make_index_sequence<1>{});
        else if constexpr (std::is_invocable_v<const F&, std::string, std::string>)
            remember(name, f, std::make_index_sequence<2>{});
        else if constexpr (std::is_invocable_v<const F&, std::string, std::string, std::string>)
            remember(name, f, std::make_index_sequence<3>{});  // sf.loadDesign: a name, a netlist and its constraints
        if constexpr (std::is_invocable_v<F, std::string>) {
            if (name == "sf.selectMcu")
                select = std::move(f);
            else if (name == "sf.loadMcu")
                loadMcu = std::move(f);
            else if (name == "sf.selectCircuit")
                selectCircuit = std::move(f);
            else if (name == "sf.loadExample")
                loadExample = std::move(f);
            else if (name == "sf.session.save")
                sessionSave = std::move(f);
            else if constexpr (std::is_invocable_r_v<std::string, F, std::string>) {
                if (name == "sf.files.read")
                    filesRead = std::move(f);
                else if (name == "sf.circuit.edit")
                    circuitEdit = std::move(f);
            }
        } else if constexpr (std::is_invocable_v<F, std::string, std::vector<std::uint8_t>>) {
            if (name == "sf.loadFirmware")
                loadFirmware = std::move(f);
        } else if constexpr (std::is_invocable_v<F, std::string, std::string, double>) {
            if (name == "sf.component.set")
                setComponent = std::move(f);
        } else if constexpr (std::is_invocable_v<F, std::string, std::string>) {
            if (name == "sf.loadCircuit")
                loadCircuit = std::move(f);
            else if (name == "sf.component.move")
                moveComponent = std::move(f);
        } else if constexpr (std::is_invocable_r_v<Signals, F, double, double>) {
            if (name == "sf.signals")
                signals = std::move(f);
        } else if constexpr (std::is_invocable_r_v<std::vector<std::string>, F>) {
            if (name == "sf.mcus")
                mcus = std::move(f);
            else if (name == "sf.circuits")
                circuits = std::move(f);
        } else if constexpr (std::is_invocable_r_v<std::string, F>) {
            if (name == "sf.chip")
                chip = std::move(f);
            else if (name == "sf.circuit")
                circuit = std::move(f);
            else if (name == "sf.files.list")
                filesList = std::move(f);
            else if (name == "sf.mode")
                mode = std::move(f);
            else if (name == "sf.session.restore")
                sessionRestore = std::move(f);
            else if (name == "sf.circuit.undo")
                circuitUndo = std::move(f);
            else if (name == "sf.circuit.redo")
                circuitRedo = std::move(f);
        } else if constexpr (std::is_invocable_r_v<bool, F, std::string, int>) {
            if (name == "sf.setPin")
                setPin = std::move(f);
        } else if constexpr (std::is_invocable_r_v<std::string, F, std::string, double>) {
            if (name == "sf.circuit.amend")
                circuitAmend = std::move(f);
        } else if constexpr (std::is_invocable_v<F, double> && !std::is_invocable_v<F, double, double>) {
            if (name == "sf.setSpeed")
                setSpeed = std::move(f);
        } else if constexpr (std::is_invocable_r_v<void, F>) {
            if (name == "sf.reset")
                reset = std::move(f);
        }
    }
    void onUIStarted(std::function<void(UI)> f) { started = std::move(f); }
    webfront::UISubscription subscribeUIClosed(std::function<void(UI)>) { return {}; }
};

class UntrustedNameDevice : public avr::Device {
public:
    UntrustedNameDevice() : Device(mcu::builtinDescription("atmega328p")) {}
    std::string_view name() const noexcept override { return "chip\xff"; }
};
}

const Scenario webStateReplacesInvalidUtf8In{"Web state replaces invalid UTF-8 in names, ELF symbols and paths", {"app", "bridge"}, [] {
    auto device = std::make_unique<UntrustedNameDevice>();
    ProgramImage image;
    image.symbols.emplace(0, "symbol\xff");
    device->load(image);
    device->serial()->transmit(0xff, 0);
    app::Simulation simulation{std::move(device)};
    TestApp web;
    auto frames = std::make_shared<Frames>();
    app::WebBridge bridge{web, simulation, "firmware\xff.hex"};
    web.started(TestUI{frames});
    const auto values = frames->waitFor(2);
    require(values.size() >= 2);  // The pusher survived and sent a subsequent frame.
    for (const auto& text : values) {
        check(std::all_of(text.begin(), text.end(), [](unsigned char c) { return c < 128; }));
        const auto state = nlohmann::json::parse(text);
        checkEqual(state["mcu"], "chip\xef\xbf\xbd");
        checkEqual(state["symbol"], "symbol\xef\xbf\xbd");
        checkEqual(state["firmware"], "firmware\xef\xbf\xbd.hex");
    }
    checkEqual(nlohmann::json::parse(values.front())["serial"], "\xc3\xbf");
}};

const Scenario resetNumbersTheSerialStreamSoThat{"A reset numbers the serial stream, so that the page drops what a frame sent before it brought",
                                                 {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    auto frames = std::make_shared<Frames>();
    app::WebBridge bridge{web, simulation, "firmware.hex"};
    bool reset = false;
    frames->beforeSend = [&] {
        if (!reset) {
            reset = true;
            web.reset();  // While the first frame is in flight
        }
    };
    web.started(TestUI{frames});
    const auto values = frames->waitFor(2);
    require(values.size() >= 2);
    checkEqual(nlohmann::json::parse(values[1])["serialRevision"].get<unsigned>(),
               nlohmann::json::parse(values[0])["serialRevision"].get<unsigned>() + 1);
}};

const Scenario mcuReplacementKeepsFrameMetadataCoherentAnd{"MCU replacement keeps frame metadata coherent and discards stale serial acknowledgements",
                                                           {"app", "bridge"}, [] {
    auto device = mcu::create("atmega328p");
    device->serial()->transmit('o', 0);
    device->serial()->transmit('l', 0);
    device->serial()->transmit('d', 0);
    app::Simulation simulation{std::move(device)};
    simulation.step();
    const auto previousStop = simulation.stopReason();
    require(previousStop);
    TestApp web;
    auto frames = std::make_shared<Frames>();
    bool replaced = false;
    app::WebBridge bridge{web, simulation, "old.hex", "AtMega328P"};
    frames->beforeSend = [&] {
        if (replaced)
            return;
        replaced = true;
        // Replace while the old frame is in flight, with its previous offset equal to zero.
        web.select("ATMEGA328P");
        simulation.access([](core::Device& mcu) {
            for (const unsigned char c : std::string_view{"replacement"})
                mcu.serial()->transmit(c, 0);
        });
    };
    web.started(TestUI{frames});
    const auto values = frames->waitFor(2);
    require(values.size() >= 2);
    const auto old = nlohmann::json::parse(values[0]);
    const auto next = nlohmann::json::parse(values[1]);
    checkEqual(old["firmware"], "old.hex");
    checkEqual(old["mcuId"], "atmega328p");
    checkEqual(old["stop"], std::string(app::toString(*previousStop)));
    checkEqual(old["serial"], "old");
    checkEqual(next["chipRevision"].get<unsigned>(), old["chipRevision"].get<unsigned>() + 1);
    checkEqual(next["serialRevision"].get<unsigned>(), old["serialRevision"].get<unsigned>() + 1);
    checkEqual(next["firmware"], "");
    checkEqual(next["mcuId"], "atmega328p");
    check(next["stop"].is_null());
    checkEqual(next["serial"], "replacement");
}};

const Scenario aResetDropsTheEdgesCountedBefore{"A reset drops the edges counted before it, even when no frame noticed the cycle counter going back",
                                                {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    // Before any frame the activity window starts at cycle 0 and the reset leaves the cycle counter at 0: only an
    // explicit reset of the activity can tell the two runs apart.
    simulation.access([](core::Device& mcu) {
        auto* pin = mcu.pin("PB0");
        pin->setExternal(true);
        pin->setExternal(false);
        pin->setExternal(true);
    });
    web.reset();
    auto frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    const auto values = frames->waitFor(1);
    require(!values.empty());
    const auto state = nlohmann::json::parse(values[0]);
    const auto pin   = std::ranges::find_if(state["pins"], [](const nlohmann::json& p) { return p["name"] == "PB0"; });
    require(pin != state["pins"].end());
    checkEqual((*pin)["edges"], 0);
    checkEqual(state["cycles"], 0);
}};

const Scenario serialPreservesEveryByteAndSequencesCrossing{"Serial preserves every byte and sequences crossing a frame boundary", {"app", "bridge"}, [] {
    auto device = mcu::create("atmega328p");
    // Split C3 A9 across the per-frame boundary. Neither byte may be decoded or replaced.
    constexpr auto frameLimit = app::WebBridge<TestApp>::maxSerialPerFrame;
    std::string bytes(frameLimit - 1, 'x');
    bytes += "\xc3\xa9";
    std::string escaped = "\"";
    for (unsigned byte = 0; byte <= 255; ++byte) {
        bytes += static_cast<char>(byte);
        escaped += std::format("\\u{:04x}", byte);
    }
    escaped += '"';
    for (const unsigned char byte : bytes)
        device->serial()->transmit(byte, 0);
    app::Simulation simulation{std::move(device)};
    TestApp web;
    auto frames = std::make_shared<Frames>();
    app::WebBridge bridge{web, simulation, ""};
    web.started(TestUI{frames});
    const auto values = frames->waitFor(2);
    require(values.size() >= 2);
    const auto first = nlohmann::json::parse(values[0])["serial"].get<std::string>();
    const auto second = nlohmann::json::parse(values[1])["serial"].get<std::string>();
    checkEqual(first, std::string(frameLimit - 1, 'x') + "\xc3\x83");  // U+00C3
    checkEqual(second, "\xc2\xa9" + nlohmann::json::parse(escaped).get<std::string>());  // U+00A9 then all 256 bytes.
    check(values[1].find("\\u00b0") != std::string::npos);  // Latin-1 degree sign is retained.
}};

const Scenario aFailedMcuInitializerPreservesTheCurrent{"A failed MCU initializer preserves the current simulation", {"app", "simulation"}, [] {
    auto device = mcu::create("atmega328p");
    const auto* original = device.get();
    app::Simulation simulation{std::move(device)};
    simulation.step();
    const auto previousStop = simulation.stopReason();
    const auto previousCycles = simulation.access([](core::Device& mcu) { return mcu.cycles(); });
    checkThrows<std::runtime_error>([&] { simulation.replace(mcu::create("atmega328p"), [](core::Device&) {
        throw std::runtime_error("initializer failed");
    }); });
    simulation.snapshot([&](core::Device& mcu, std::optional<StopReason> reason) {
        checkEqual(&mcu, original);
        checkEqual(mcu.cycles(), previousCycles);
        checkEqual(reason, previousStop);
    });
}};

namespace {
/// Calls `action`, which must reject with a BridgeError, and returns it.
template <typename Action>
webfront::BridgeError rejection(Action&& action) {
    try {
        action();
    } catch (const webfront::BridgeError& error) {
        return error;
    }
    fail("no BridgeError was thrown");
    throw std::logic_error{"unreachable"};
}
}  // namespace

const Scenario sfMcusReturnsTheCatalogAsA{"sf.mcus returns the catalog as a list", {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    const auto names = web.mcus();
    check(std::ranges::find(names, std::string{"atmega328p"}) != names.end());
}};

const Scenario mcuAndFirmwareLoadingErrorsCarryA{"MCU and firmware loading errors carry a typed code", {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};

    const auto unknown = rejection([&] { web.select("no-such-mcu"); });
    checkEqual(unknown.code(), app::error_code::unknownMcu);
    checkEqual(std::string{unknown.what()}, "Unknown MCU: no-such-mcu");

    auto broken = mcu::builtinDescription("atmega328p");
    broken["clockHz"] = "fast";
    const auto invalidMcu = rejection([&] { web.loadMcu(broken.dump()); });
    checkEqual(invalidMcu.code(), app::error_code::invalidMcu);
    check(std::string{invalidMcu.what()}.contains("clockHz"));  // The JSON path leads the message.

    const std::string badHex = ":10000000ZZ\n";
    const auto invalidFirmware = rejection([&] { web.loadFirmware("bad.hex", {badHex.begin(), badHex.end()}); });
    checkEqual(invalidFirmware.code(), app::error_code::invalidFirmware);
    check(std::string{invalidFirmware.what()}.contains("(line 1)"));

    // A rejected load leaves the simulation as it was.
    checkEqual(simulation.access([](core::Device& mcu) { return std::string{mcu.name()}; }), "ATmega328P");
}};

const Scenario aChipWithoutAProcessorCrossesTheBridge{"A chip without a processor is selected through the bridge, which refuses what only a processor does",
                                                     {"app", "bridge", "fpga"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    auto            frames = std::make_shared<Frames>();
    app::WebBridge  bridge{web, simulation, ""};
    web.started(TestUI{frames});
    web.select("GW1NSR-4C");  // Whatever the case, as for a microcontroller
    checkEqual(simulation.access([](core::Device& chip) { return std::string{chip.name()}; }), "GW1NSR-4C");
    check(simulation.access([](core::Device& chip) { return chip.processor() == nullptr; }));

    // Its frames say so: no program counter, no register, and its pins.
    auto        state = nlohmann::json::object();
    std::size_t seen  = 0;
    for (int attempt = 0; attempt < 100 && state.value("mcu", std::string{}) != "GW1NSR-4C"; ++attempt) {
        const auto values = frames->waitFor(seen + 1);
        require(!values.empty());
        seen  = values.size();
        state = nlohmann::json::parse(values.back());
    }
    checkEqual(state["mcu"], "GW1NSR-4C");
    checkEqual(state["arch"], "fpga");
    checkEqual(state["mcuId"], "gw1nsr-4c");
    checkEqual(state["processor"], false);
    check(state["supplyVoltage"].get<double>() == approx(3.3));  // What feeds the chip, not the 5 V of an ATmega328P (#304)
    for (const auto& pin : state["pins"])
        check(pin["volts"].get<double>() <= 3.3 + 1e-9);
    check(state["pc"].is_null());
    checkEqual(state["symbol"], "");
    check(state["registers"].empty());
    checkEqual(state["pins"].size(), std::size_t{39});

    // A firmware a processor would take has nowhere to go: the code says why, and it is not a firmware refused.
    const std::string hex = ":020000000C945E\n:00000001FF\n";
    const auto refused = rejection([&] { web.loadFirmware("one.hex", {hex.begin(), hex.end()}); });
    checkEqual(refused.code(), app::error_code::noProcessor);

    // A step has nothing to execute: it leaves the chip where it is, and the simulation paused.
    simulation.step();
    check(!simulation.isRunning());
    checkEqual(simulation.access([](core::Device& chip) { return chip.cycles(); }), Cycles{0});

    web.select("atmega328p");
    check(simulation.access([](core::Device& chip) { return chip.processor() != nullptr; }));

    // A circuit made for the FPGA whose clock does not fit is refused before it replaces anything: the microcontroller
    // and its board stay.
    auto wrong = circuit::builtinDescription("fpga-blink");
    wrong["chip"]["oscillators"] = nlohmann::json::array({{{"pin", 45}, {"hz", 10'000'000}}});
    const auto refusedClock = rejection([&] { web.loadCircuit("wrong.json", wrong.dump()); });
    checkEqual(refusedClock.code(), app::error_code::invalidCircuit);
    check(std::string{refusedClock.what()}.starts_with("/chip/oscillators/0: "));
    wrong["chip"]["oscillators"] = nlohmann::json::array({{{"pin", 5}, {"hz", 27'000'000}}});  // A supply pin
    check(std::string{rejection([&] { web.loadCircuit("wrong.json", wrong.dump()); }).what()}.starts_with("/chip/oscillators/0: "));
    checkEqual(simulation.access([](core::Device& chip) { return std::string{chip.name()}; }), "ATmega328P");
    // The circuit as it is shipped is taken, with its chip and its clock.
    web.loadCircuit("fpga-blink.json", circuit::builtinDescription("fpga-blink").dump());
    checkEqual(simulation.access([](core::Device& chip) { return std::string{chip.name()}; }), "GW1NSR-4C");

    // That circuit is a Tang Nano 4K, whose bank 3 is at 1.8 V: a pin of that bank set high from the page is at 1.8 V, a
    // pin of the bank 1 at the 3.3 V of the chip, and the frames say so (#304).
    check(web.setPin("IOB6A", 1));   // The pin 16, bank 3
    check(web.setPin("IOT26A", 1));  // The pin 39, bank 1
    const auto voltsOf = [](const nlohmann::json& frame, std::string_view name) {
        for (const auto& pin : frame.value("pins", nlohmann::json::array()))
            if (pin.at("name").get<std::string>() == name)
                return pin.at("volts").get<double>();
        return -1.0;
    };
    auto latest = nlohmann::json::object();
    for (int attempt = 0; attempt < 100 && voltsOf(latest, "IOT26A") != 3.3; ++attempt) {
        const auto values = frames->waitFor(seen + 1);
        require(!values.empty());
        seen   = values.size();
        latest = nlohmann::json::parse(values.back());
    }
    check(voltsOf(latest, "IOT26A") == approx(3.3));
    check(voltsOf(latest, "IOB6A") == approx(1.8));
    check(latest["supplyVoltage"].get<double>() == approx(3.3));
}};

const Scenario theManifestOfTheProjectIsGivenToThePage{"The page is given the manifest of the project, or what is wrong with it", {"app", "bridge", "project"}, [] {
    const auto directory = std::filesystem::temp_directory_path() / "siliconforge-bridge-project";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", std::nullopt, nullptr, {}, directory};
    using Json = nlohmann::json;
    const auto project = [&] { return Json::parse(web.call("sf.project")); };

    // No file: a microcontroller project, with nothing else said.
    auto answer = project();
    checkEqual(answer.at("file"), "siliconforge.json");
    // Where the project is, on the workstation: the page keeps by project the commands the person agreed to run (#346).
    check(std::filesystem::equivalent(std::filesystem::path{std::u8string{reinterpret_cast<const char8_t*>(answer.at("root").get<std::string>().c_str())}}, directory));
    check(answer.at("problem").is_null());
    checkEqual(answer.at("manifest").at("declared"), false);
    checkEqual(answer.at("manifest").at("environment"), "mcu");

    // The file is read at each call: written, it is what the project says of itself.
    { std::ofstream{directory / "siliconforge.json"} << R"({"formatVersion": 1, "environment": "fpga", "board": "tang-nano-9k", "sources": ["rtl/top.v"], "top": "top",
                                                         "design": "build/top.json", "constraints": "tang-nano-9k.cst"})"; }
    answer = project();
    check(answer.at("problem").is_null());
    checkEqual(answer.at("manifest").at("declared"), true);
    checkEqual(answer.at("manifest").at("chip"), "gw1nr-9");  // The chip its board carries
    checkEqual(answer.at("manifest").at("design"), "build/top.json");

    // Wrong, it is not given: the page is told where and why.
    { std::ofstream{directory / "siliconforge.json"} << R"({"formatVersion": 1, "environment": "fpga", "sources": ["../top.v"]})"; }
    answer = project();
    check(answer.at("manifest").is_null());
    checkEqual(answer.at("problem").at("path"), "/sources/0");
    check(answer.at("problem").at("message").get<std::string>().contains(".."));

    // A manifest that is a link out of the working directory is not read: the page is told, and given nothing of it.
    const auto elsewhere = std::filesystem::temp_directory_path() / "siliconforge-bridge-project-elsewhere.json";
    { std::ofstream{elsewhere} << R"({"formatVersion": 1, "environment": "fpga", "board": "tang-nano-4k"})"; }
    std::filesystem::remove(directory / "siliconforge.json");
    std::error_code linking;
    std::filesystem::create_symlink(elsewhere, directory / "siliconforge.json", linking);
    if (!linking) {  // Making a link needs a privilege a machine may not give
        answer = project();
        check(answer.at("manifest").is_null());
        check(answer.at("problem").at("message").get<std::string>().contains("is a link"));
        std::filesystem::remove(directory / "siliconforge.json");
        // A link to a file inside the working directory is refused as well: the same rule as project::read().
        { std::ofstream{directory / "other.json"} << R"({"formatVersion": 1, "environment": "mcu"})"; }
        std::filesystem::create_symlink(directory / "other.json", directory / "siliconforge.json", linking);
        if (!linking) {
            answer = project();
            check(answer.at("manifest").is_null());
            check(answer.at("problem").at("message").get<std::string>().contains("is a link"));
            std::filesystem::remove(directory / "siliconforge.json");
        }
    }
    std::filesystem::remove(elsewhere);
    // A manifest larger than a manifest may be is not read either.
    { std::ofstream{directory / "siliconforge.json"} << std::string(siliconforge::project::maxManifestBytes + 1, ' '); }
    answer = project();
    check(answer.at("manifest").is_null());
    check(answer.at("problem").at("message").get<std::string>().contains("Larger"));
    std::error_code error;
    std::filesystem::remove_all(directory, error);
}};

const Scenario aDesignIsStartedInAProjectWithoutAManifest{"A design is started for a board in a project that has no manifest, over no file that is there", {"app", "bridge", "project", "build"}, [] {
    const auto directory = std::filesystem::temp_directory_path() / "siliconforge-bridge-start";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    using Json = nlohmann::json;
    const auto source = [](const char* relative) {
        std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    const auto text = [&](const char* relative) {
        std::ifstream file{directory / relative, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", std::nullopt, nullptr, {}, directory};

    then("what can be started is said: a board, the chip it carries, the files", [&] {
        const auto templates = Json::parse(web.call("sf.project.templates"));
        require(templates.size() == 2);
        checkEqual(templates[0].at("board"), "tang-nano-4k");
        checkEqual(templates[0].at("name"), "Tang Nano 4K");
        checkEqual(templates[0].at("chip"), "gw1nsr-4c");
        check(templates[0].at("files") == Json({"rtl/blink.v", "tang-nano-4k.cst", ".gitignore", "siliconforge.json"}));
        checkEqual(templates[1].at("chip"), "gw1nr-9");
        check(templates[1].at("files") == Json({"rtl/blink.v", "tang-nano-9k.cst", ".gitignore", "siliconforge.json"}));
        // In each language a design is started in: Verilog, which `files` is, and VHDL.
        check(templates[0].at("languages").at("verilog") == templates[0].at("files"));
        check(templates[0].at("languages").at("vhdl") == Json({"rtl/blink.vhd", "tang-nano-4k.cst", ".gitignore", "siliconforge.json"}));
    });
    then("a design is started in VHDL when it is asked for: its source, and commands that go through GHDL", [&] {
        const auto started = Json::parse(bridge.startProject(R"({"board": "tang-nano-4k", "language": "vhdl"})"));
        checkEqual(started.at("language"), "vhdl");
        check(started.at("created") == Json({"rtl/blink.vhd", "tang-nano-4k.cst", ".gitignore", "siliconforge.json"}));
        check(text("rtl/blink.vhd").contains("entity blink is"));
        check(!std::filesystem::exists(directory / "rtl" / "blink.v"));
        const auto manifest = siliconforge::project::parse(text("siliconforge.json"));
        if (!manifest)
            fail(manifest.error().path, ": ", manifest.error().message);
        check(manifest->sources == std::vector<std::string>{"rtl/blink.vhd"});
        require(manifest->build.size() == 5);
        // GHDL writes the source as Verilog, Yosys and the others do with it what they do with a source in Verilog.
        checkEqual(manifest->build[0], std::string{"ghdl synth --std=08 --out=verilog rtl/blink.vhd -e blink > build/blink.v"});
        checkEqual(manifest->build[1], std::string{"yosys -q -p \"read_verilog build/blink.v; rename -hide */w:n[0123456789]*; hierarchy -check -top blink; proc; opt; memory -nomap; opt; "
                                                   "write_json build/blink.json\""});
        checkEqual(manifest->build[2],
                   std::string{"yosys -q -p \"read_verilog build/blink.v; synth_gowin -top blink -json build/synth.json; tee -q -o build/usage.json stat -json\""});
        check(manifest->build[3].contains("--device GW1NSR-LV4CQN48PC6/I5 --vopt family=GW1NS-4 --vopt cst=tang-nano-4k.cst"));
        check(manifest->program == std::vector<std::string>{"openFPGALoader -b tangnano4k build/blink.fs"});
    });
    then("a language no design is started in is refused, and nothing is written; a board by its name is in Verilog", [&] {
        checkEqual(rejection([&] { (void)bridge.startProject(R"({"board": "tang-nano-4k", "language": "chisel"})"); }).code(), app::error_code::projectExists);
        checkEqual(rejection([&] { (void)bridge.startProject(R"({"language": "vhdl"})"); }).code(), app::error_code::projectExists);
        check(std::filesystem::is_empty(directory));
        checkEqual(Json::parse(bridge.startProject(R"({"board": "tang-nano-4k"})")).at("language"), "verilog");
        check(std::filesystem::exists(directory / "rtl" / "blink.v"));
    });
    then("started, the project has the source and the constraints of the shipped design, and a manifest that is read", [&] {
        const auto started = Json::parse(bridge.startProject("tang-nano-9k"));
        check(started.at("created") == Json({"rtl/blink.v", "tang-nano-9k.cst", ".gitignore", "siliconforge.json"}));
        check(started.at("kept").empty());
        checkEqual(text("rtl/blink.v"), source("designs/blink/blink.v"));
        checkEqual(text("tang-nano-9k.cst"), source("designs/blink/tang-nano-9k.cst"));
        check(text(".gitignore").contains("build/"));
        const auto manifest = siliconforge::project::read(directory);
        require(manifest.has_value());
        checkEqual(manifest->environment, std::string{"fpga"});
        checkEqual(manifest->board, std::string{"tang-nano-9k"});
        checkEqual(manifest->chip, std::string{"gw1nr-9"});
        checkEqual(manifest->top, std::string{"blink"});
        require(manifest->build.size() == 4);
        check(manifest->build[0].contains("write_json build/blink.json"));
        check(manifest->build[1].contains("synth_gowin -top blink -json build/synth.json"));
        check(manifest->build[2].contains("--device GW1NR-LV9QN88PC6/I5 --vopt family=GW1N-9C --vopt cst=tang-nano-9k.cst"));
        checkEqual(manifest->build[3], std::string{"gowin_pack -d GW1N-9C -o build/blink.fs build/pnr.json"});
        // What puts the bitstream in the board: its name for openFPGALoader.
        check(manifest->program == std::vector<std::string>{"openFPGALoader -b tangnano9k build/blink.fs"});
        checkEqual(manifest->design, std::string{"build/blink.json"});
        checkEqual(manifest->timing, std::string{"build/timing.json"});
        // sf.project gives it to the page, and sf.build asks for its commands to be approved.
        checkEqual(Json::parse(web.call("sf.project")).at("manifest").at("declared"), true);
        checkEqual(Json::parse(bridge.build("{}")).at("status"), "approval");
        // A project that has a manifest is started no more, whatever the board.
        checkEqual(rejection([&] { (void)bridge.startProject("tang-nano-4k"); }).code(), app::error_code::projectExists);
        check(!std::filesystem::exists(directory / "tang-nano-4k.cst"));
    });
    then("a file that is there is kept as it is; a board no design starts for is refused", [&] {
        std::filesystem::create_directories(directory / "rtl");
        { std::ofstream{directory / "rtl" / "blink.v", std::ios::binary} << "// mine\n"; }
        { std::ofstream{directory / ".gitignore", std::ios::binary} << "*.log\n"; }
        const auto started = Json::parse(bridge.startProject("tang-nano-4k"));
        check(started.at("created") == Json({"tang-nano-4k.cst", "siliconforge.json"}));
        check(started.at("kept") == Json({"rtl/blink.v", ".gitignore"}));
        checkEqual(text("rtl/blink.v"), std::string{"// mine\n"});
        checkEqual(text(".gitignore"), std::string{"*.log\n"});
    });
    then("a board no design starts for is refused, and nothing is written", [&] {
        checkEqual(rejection([&] { (void)bridge.startProject("mega2560"); }).code(), app::error_code::projectExists);
        check(std::filesystem::is_empty(directory));
    });
    then("the service starts no design: it builds none", [&] {
        app::Simulation other{mcu::create("atmega328p")};
        TestApp         page;
        app::WebBridge  service{page, other, "", "atmega328p", nullptr, {}, directory, app::Capabilities::saas()};
        check(std::ranges::find(page.registered, std::string{"sf.project.start"}) == page.registered.end());
        check(std::ranges::find(page.registered, std::string{"sf.project.templates"}) == page.registered.end());
    });
}};

/// A design started for `board` is built with the open toolchain of the machine, as the Build button does: the
/// commands of its manifest run, the netlist is loaded in `chip`, both reports are read and the bitstream is there.
/// Skipped where the toolchain is not installed (it is on no machine of the CI): run it with the OSS CAD Suite in the
/// PATH, or named by SILICONFORGE_OSS_CAD_SUITE. In VHDL it also needs GHDL, which the suite for Windows does not have:
/// SILICONFORGE_GHDL names a release of it.
void buildsWithTheToolchainOfTheMachine(const char* board, const char* chip, std::uint64_t registers, std::uint64_t pins, const std::string& hdl = "verilog") {
    using Json = nlohmann::json;
    const auto chain = app::toolchain::discover();
    for (const char* needed : {"yosys", "nextpnr-himbaechel", "gowin_pack", "ghdl"}) {
        if (std::string_view{needed} == "ghdl" && hdl != "vhdl")
            continue;
        if (const auto tool = std::ranges::find(chain.tools, std::string{needed}, &app::toolchain::Tool::name); tool == chain.tools.end() || !tool->path) {
            skip(needed, " is not on this machine: put the OSS CAD Suite in the PATH, or name it with SILICONFORGE_OSS_CAD_SUITE (and GHDL with SILICONFORGE_GHDL)");
            return;
        }
    }
    const auto directory = std::filesystem::temp_directory_path() / (std::string{"siliconforge-bridge-real-"} + board + "-" + hdl);
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", std::nullopt, nullptr, {}, directory};
    web.select(chip);
    check(Json::parse(bridge.startProject(Json{{"board", board}, {"language", hdl}}.dump())).at("kept").empty());
    const auto commands = Json::parse(web.call("sf.project")).at("manifest").at("build");
    requireEqual(commands.size(), std::size_t{hdl == "vhdl" ? 5U : 4U});
    const auto built = Json::parse(bridge.build(Json{{"approve", commands}}.dump()));
    if (built.at("status") != "built")  // What the tools said, to read in the report of the test
        fail(built.dump(1));
    check(built.at("loaded") == Json({{"design", "build/blink.json"}, {"constraints", std::string{board} + ".cst"}}));
    check(built.at("diagnostics").empty());
    checkEqual(built.at("toolchain").at("ready"), true);
    // What the synthesis for the chip counts, of what the chip holds: the 24 flip-flops of the counter, and the tables
    // its adder takes (26 with Yosys 0.72: the count is the one of the version that is installed).
    const auto& usage = built.at("usage");
    checkEqual(usage.at("written"), true);
    check(usage.at("problem").is_null());
    checkEqual(usage.at("resources")[0].at("name"), "luts");
    check(usage.at("resources")[0].at("used").get<std::uint64_t>() >= 24);
    checkEqual(usage.at("resources")[0].at("over"), false);
    checkEqual(usage.at("resources")[1].at("used"), 24);
    checkEqual(usage.at("resources")[1].at("available"), registers);
    // What place and route says: the clock of the 27 MHz crystal is met, and the placed design takes its 3 pins.
    const auto& timing = built.at("timing");
    checkEqual(timing.at("written"), true);
    check(timing.at("problem").is_null());
    requireEqual(timing.at("clocks").size(), std::size_t{1});
    checkEqual(timing.at("clocks")[0].at("constraint"), 27.0);
    checkEqual(timing.at("clocks")[0].at("met"), true);  // The build succeeded: place and route fails on a clock that is not met
    check(timing.at("clocks")[0].at("achieved").get<double>() > 27.0);
    check(std::ranges::find(timing.at("placed"), Json({{"name", "IOB"}, {"used", 3}, {"available", pins}, {"over", false}})) != timing.at("placed").end());
    // The bitstream is what would be programmed in the chip.
    check(std::filesystem::file_size(directory / "build" / "blink.fs") > 100'000);
    // The netlist the first command wrote is the one the chip was configured with: its top is the design.
    {
        std::ifstream netlist{directory / "build" / "blink.json", std::ios::binary};
        const auto    written = Json::parse(std::string{std::istreambuf_iterator<char>{netlist}, {}});
        check(written.at("modules").contains("blink"));
    }
    checkEqual(Json::parse(web.call("sf.project")).at("manifest").at("chip"), chip);
    std::filesystem::remove_all(directory);
}

const Scenario aDesignStartedForATangNano4KIsBuiltByTheToolchainOfTheMachine{
    "A design started for a Tang Nano 4K is built by the open toolchain of the machine, down to the bitstream", {"app", "bridge", "project", "build", "toolchain"},
    [] { buildsWithTheToolchainOfTheMachine("tang-nano-4k", "gw1nsr-4c", 3456, 39); }};

const Scenario aDesignStartedForATangNano9KIsBuiltByTheToolchainOfTheMachine{
    "A design started for a Tang Nano 9K is built by the open toolchain of the machine, down to the bitstream", {"app", "bridge", "project", "build", "toolchain"},
    [] { buildsWithTheToolchainOfTheMachine("tang-nano-9k", "gw1nr-9", 6480, 71); }};

// The same in VHDL, through GHDL: run by hand on Linux with the GHDL of the OSS CAD Suite, and on Windows with a release
// of GHDL beside the suite.
const Scenario aDesignStartedInVhdlForATangNano4KIsBuiltByTheToolchainOfTheMachine{
    "A design started in VHDL for a Tang Nano 4K is built by the open toolchain of the machine, down to the bitstream",
    {"app", "bridge", "project", "build", "toolchain", "vhdl"},
    [] { buildsWithTheToolchainOfTheMachine("tang-nano-4k", "gw1nsr-4c", 3456, 39, "vhdl"); }};

const Scenario aDesignStartedInVhdlForATangNano9KIsBuiltByTheToolchainOfTheMachine{
    "A design started in VHDL for a Tang Nano 9K is built by the open toolchain of the machine, down to the bitstream",
    {"app", "bridge", "project", "build", "toolchain", "vhdl"},
    [] { buildsWithTheToolchainOfTheMachine("tang-nano-9k", "gw1nr-9", 6480, 71, "vhdl"); }};

const Scenario aProjectIsBuiltOnceItsCommandsAreApproved{"A project is built once its commands are approved: they run, their messages are read, and the design is loaded", {"app", "bridge", "project", "build"}, [] {
    const auto directory = std::filesystem::temp_directory_path() / "siliconforge-bridge-build";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "prebuilt");
    using Json = nlohmann::json;
    const auto source = [](const char* relative) {
        std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    // The project: a netlist made beforehand, which its "build" copies where the manifest says the design is, after a
    // command that prints what a synthesis tool would. No command makes build/: the directory of what the manifest
    // says is written is made before the commands run.
    { std::ofstream{directory / "prebuilt" / "blink.json", std::ios::binary} << source("designs/blink/blink.json"); }
    { std::ofstream{directory / "tang-nano-4k.cst", std::ios::binary} << source("designs/blink/tang-nano-4k.cst"); }
#if defined(_WIN32)
    const std::vector<std::string> commands{"echo rtl/blink.v:4: Warning: something to see", "copy /y prebuilt\\blink.json build\\top.json"};
#else
    const std::vector<std::string> commands{"echo 'rtl/blink.v:4: Warning: something to see'", "cp prebuilt/blink.json build/top.json"};
#endif
    const auto manifest = [&](std::vector<std::string> build) {
        std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1},      {"environment", "fpga"},        {"board", "tang-nano-4k"},
                                                               {"build", std::move(build)}, {"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"}}
                                                              .dump();
    };
    manifest(commands);
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", std::nullopt, nullptr, {}, directory};
    const auto      build = [&](const Json& request) { return Json::parse(bridge.build(request.dump())); };
    check(std::ranges::find(web.registered, std::string{"sf.build"}) != web.registered.end());

    then("the project is given as one for Gowin EDA: its sources, its pins, the clock of its board", [&] {
        check(std::ranges::find(web.registered, std::string{"sf.project.gowin"}) != web.registered.end());
        const auto project = [&](Json more) {
            Json written{{"formatVersion", 1}, {"environment", "fpga"}, {"board", "tang-nano-4k"}, {"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"}};
            written.update(more);
            std::ofstream{directory / "siliconforge.json"} << written.dump();
        };
        project({{"sources", {"rtl/blink.v", "rtl/pkg.vhd", "gen/top.py"}}, {"top", "blink"}});
        const auto given = Json::parse(web.call("sf.project.gowin"));
        checkEqual(given.at("project").at("path"), "blink.gprj");
        checkEqual(given.at("project").at("state"), "new");
        checkEqual(given.at("timing").at("state"), "new");
        // As the projects of the maker of the board are written: the part, then the files with their kind.
        checkEqual(given.at("project").at("text").get<std::string>(),
                   "<?xml version=\"1\" encoding=\"UTF-8\"?>\n<!DOCTYPE gowin-fpga-project>\n<Project>\n    <Template>FPGA</Template>\n    <Version>5</Version>\n"
                   "    <Device name=\"GW1NSR-4C\" pn=\"GW1NSR-LV4CQN48PC6/I5\">gw1nsr4c-000</Device>\n    <FileList>\n"
                   "        <File path=\"rtl/blink.v\" type=\"file.verilog\" enable=\"1\"/>\n"
                   "        <File path=\"rtl/pkg.vhd\" type=\"file.vhdl\" enable=\"1\"/>\n"
                   "        <File path=\"tang-nano-4k.cst\" type=\"file.cst\" enable=\"1\"/>\n"
                   "        <File path=\"blink.sdc\" type=\"file.sdc\" enable=\"1\"/>\n"
                   "    </FileList>\n</Project>\n");
        check(given.at("device") == Json({{"series", "GW1NSR-4C"}, {"partNumber", "GW1NSR-LV4CQN48PC6/I5"}, {"device", "gw1nsr4c-000"}}));
        check(given.at("files") == Json::array({"rtl/blink.v", "rtl/pkg.vhd", "tang-nano-4k.cst", "blink.sdc"}));
        check(given.at("left") == Json::array({"gen/top.py"}));  // A generator: Gowin EDA has no kind for it
        checkEqual(given.at("top"), "blink");  // Not in the project file: the person is told which module to choose
        // The 27 MHz oscillator of the board is on the pin 45, where the constraints place clk.
        check(given.at("clocks") == Json::array({{{"port", "clk"}, {"hz", 27000000}, {"pin", 45}}}));
        checkEqual(given.at("timing").at("path"), "blink.sdc");
        check(given.at("timing").at("text").get<std::string>().ends_with("create_clock -name clk -period 37.037 -waveform {0 18.519} [get_ports {clk}]\n"));
        check(given.at("problems").empty());
        // Nothing was written: the page writes what it is given.
        check(!std::filesystem::exists(directory / "blink.gprj") && !std::filesystem::exists(directory / "blink.sdc"));

        // Written in the project directory, the constraints of time and the project that lists them; written again as
        // they are, nothing changes; a project file that says something else is replaced.
        check(std::ranges::find(web.registered, std::string{"sf.project.gowin.write"}) != web.registered.end());
        const auto read = [&](const char* name) {
            std::ifstream file{directory / name, std::ios::binary};
            std::string   text{std::istreambuf_iterator<char>{file}, {}};
            std::erase(text, '\r');
            return text;
        };
        // What is written is what was shown: the two files as sf.project.gowin gave them.
        const auto approve = [](const Json& shown) {
            return std::vector<std::string>{
                Json{{"project", shown.at("project")}, {"timing", shown.at("timing")}, {"left", shown.at("left")}, {"problems", shown.at("problems")}}.dump()};
        };
        const auto first   = Json::parse(web.call("sf.project.gowin.write", approve(given)));
        check(first.at("written") == Json::array({"blink.sdc", "blink.gprj"}));
        check(first.at("unchanged").empty());
        checkEqual(first.at("project"), "blink.gprj");
        check(first.at("left") == Json::array({"gen/top.py"}));
        checkEqual(read("blink.gprj"), given.at("project").at("text").get<std::string>());
        checkEqual(read("blink.sdc"), given.at("timing").at("text").get<std::string>());
        // What was shown before the files were there is not what would be written now: refused, nothing changes.
        checkEqual(rejection([&] { web.call("sf.project.gowin.write", approve(given)); }).code(), siliconforge::app::project::code::fileChanged);
        checkEqual(rejection([&] { web.call("sf.project.gowin.write", {"{}"}); }).code(), siliconforge::app::project::code::fileChanged);
        {
            // What was said of the project is part of what was agreed to: the same files with another warning are not.
            auto now = Json::parse(web.call("sf.project.gowin"));
            now["problems"] = Json::array({{{"file", "tang-nano-4k.cst"}, {"line", 1}, {"message", "not what was shown"}}});
            checkEqual(rejection([&] { web.call("sf.project.gowin.write", approve(now)); }).code(), siliconforge::app::project::code::fileChanged);
        }
        const auto again = Json::parse(web.call("sf.project.gowin.write", approve(Json::parse(web.call("sf.project.gowin")))));
        check(again.at("written").empty());
        check(again.at("unchanged") == Json::array({"blink.sdc", "blink.gprj"}));
        checkEqual(Json::parse(web.call("sf.project.gowin")).at("project").at("state"), "same");
        // A project file that says something else, one the person may have written: said to be replaced, then replaced.
        { std::ofstream{directory / "blink.gprj", std::ios::binary} << "<Project/>\n"; }
        const auto warned = Json::parse(web.call("sf.project.gowin"));
        checkEqual(warned.at("project").at("state"), "replaces");
        checkEqual(warned.at("timing").at("state"), "same");
        check(warned.at("project").at("version").is_string());
        // The file changes again while it is shown: what was agreed to is not replacing this one.
        { std::ofstream{directory / "blink.gprj", std::ios::binary} << "<Project><!-- mine --></Project>\n"; }
        checkEqual(rejection([&] { web.call("sf.project.gowin.write", approve(warned)); }).code(), siliconforge::app::project::code::fileChanged);
        checkEqual(read("blink.gprj"), std::string{"<Project><!-- mine --></Project>\n"});
        const auto replaced = Json::parse(web.call("sf.project.gowin.write", approve(Json::parse(web.call("sf.project.gowin")))));
        check(replaced.at("written") == Json::array({"blink.gprj"}));
        check(replaced.at("unchanged") == Json::array({"blink.sdc"}));
        checkEqual(read("blink.gprj"), given.at("project").at("text").get<std::string>());
        // A project file that cannot be replaced (its line ends are mixed) refuses the whole: the constraints of time
        // are not written beside a project file that is not.
        std::filesystem::remove(directory / "blink.sdc");
        { std::ofstream{directory / "blink.gprj", std::ios::binary} << "<Project>\r\n</Project>\n"; }
        const auto mixed = Json::parse(web.call("sf.project.gowin"));
        checkEqual(mixed.at("timing").at("state"), "new");
        checkEqual(mixed.at("project").at("state"), "replaces");
        checkEqual(rejection([&] { web.call("sf.project.gowin.write", approve(mixed)); }).code(), siliconforge::app::project::code::notEditable);
        check(!std::filesystem::exists(directory / "blink.sdc"));
        std::filesystem::remove(directory / "blink.gprj");

        // Without a top, the project has the name of its directory. Constraints of time of its own are listed, and none
        // is written for it.
        project({{"sources", {"rtl/blink.v", "timing/board.sdc"}}});
        const auto own = Json::parse(web.call("sf.project.gowin"));
        checkEqual(own.at("project").at("path").get<std::string>(), directory.filename().string() + ".gprj");
        check(own.at("timing").is_null());
        check(own.at("files") == Json::array({"rtl/blink.v", "timing/board.sdc", "tang-nano-4k.cst"}));

        // A constraint on a pin the chip does not have is said, with its line; the others still give the clock.
        { std::ofstream{directory / "wrong.cst", std::ios::binary} << "IO_LOC \"clk\" 45;\nIO_LOC \"led\" 99;\n"; }
        Json wrong{{"formatVersion", 1}, {"environment", "fpga"}, {"board", "tang-nano-4k"}, {"design", "build/top.json"}, {"constraints", "wrong.cst"},
                   {"sources", {"rtl/blink.v"}}, {"top", "blink"}};
        std::ofstream{directory / "siliconforge.json"} << wrong.dump();
        const auto said = Json::parse(web.call("sf.project.gowin"));
        require(said.at("problems").size() == 1);
        checkEqual(said.at("problems")[0].at("file"), "wrong.cst");
        checkEqual(said.at("problems")[0].at("line"), 2);
        check(said.at("problems")[0].at("message").get<std::string>().contains("99"));
        checkEqual(said.at("clocks").size(), std::size_t{1});

        // A project that is built with Gowin EDA only names no design: its constraints of pins are among its sources,
        // and the clock of the board is found there all the same.
        std::ofstream{directory / "siliconforge.json"}
            << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"board", "tang-nano-4k"}, {"sources", {"rtl/blink.v", "tang-nano-4k.cst"}}, {"top", "blink"}}.dump();
        const auto sourced = Json::parse(web.call("sf.project.gowin"));
        check(sourced.at("files") == Json::array({"rtl/blink.v", "tang-nano-4k.cst", "blink.sdc"}));
        check(sourced.at("clocks") == Json::array({{{"port", "clk"}, {"hz", 27000000}, {"pin", 45}}}));
        check(sourced.at("timing").is_object());
        // What is not a constraints file is said with its line, and the project is still given.
        { std::ofstream{directory / "broken.cst", std::ios::binary} << "IO_LOC \"clk\" 45;\nIO_LOC oops\n"; }
        std::ofstream{directory / "siliconforge.json"}
            << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"board", "tang-nano-4k"}, {"sources", {"rtl/blink.v", "broken.cst"}}}.dump();
        const auto broken = Json::parse(web.call("sf.project.gowin"));
        require(broken.at("problems").size() == 1);
        checkEqual(broken.at("problems")[0].at("file"), "broken.cst");
        checkEqual(broken.at("problems")[0].at("line"), 2);
        check(broken.at("project").at("text").get<std::string>().contains("broken.cst"));

        // Not a project Gowin EDA can take: a microcontroller project, an FPGA project without a board.
        std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1}, {"environment", "mcu"}}.dump();
        checkEqual(rejection([&] { web.call("sf.project.gowin"); }).code(), app::error_code::notExportable);
        std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"chip", "gw1nsr-4c"}}.dump();
        checkEqual(rejection([&] { web.call("sf.project.gowin"); }).code(), app::error_code::notExportable);
        std::ofstream{directory / "siliconforge.json"} << "{";
        checkEqual(rejection([&] { web.call("sf.project.gowin"); }).code(), app::error_code::invalidProject);
        manifest(commands);
    });

    then("the board is programmed by the commands the person agreed to, and a build never runs with them", [&] {
        check(std::ranges::find(web.registered, std::string{"sf.program"}) != web.registered.end());
        const auto program = [&](const Json& request) { return Json::parse(bridge.program(request.dump())); };
        const auto project = [&](const Json& loaders) {
            std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1},        {"environment", "fpga"},        {"board", "tang-nano-4k"},
                                                                   {"build", {"echo built"}}, {"program", loaders}, {"design", "build/top.json"},
                                                                   {"constraints", "tang-nano-4k.cst"}}
                                                                  .dump();
        };
#if defined(_WIN32)
        const std::vector<std::string> loads{"echo write to SRAM", "echo done"}, fails{"echo unable to open ftdi device", "exit 1", "echo never"},
            lasts{"ping -n 30 127.0.0.1 >nul"};
#else
        const std::vector<std::string> loads{"echo 'write to SRAM'", "echo done"}, fails{"echo 'unable to open ftdi device'", "exit 1", "echo never"},
            lasts{"sleep 30"};
#endif
        project(loads);
        // Shown first: nothing runs without the very commands of the manifest.
        check(program(Json::object()) == Json({{"status", "approval"}, {"commands", loads}}));
        check(program({{"approve", {"echo other"}}}) == Json({{"status", "approval"}, {"commands", loads}}));
        const auto done = program({{"approve", loads}});
        checkEqual(done.at("status"), "programmed");
        require(done.at("steps").size() == 2);
        check(done.at("steps")[0].at("output").get<std::string>().contains("write to SRAM"));
        check(done.at("manifest").at("program") == Json(loads));
        check(done.at("toolchain").contains("ready"));
        // What the loader says when no board answers is kept, and the commands after it do not run.
        project(fails);
        const auto failed = program({{"approve", fails}});
        checkEqual(failed.at("status"), "failed");
        require(failed.at("steps").size() == 2);
        check(failed.at("steps")[0].at("output").get<std::string>().contains("unable to open ftdi device"));
        checkEqual(failed.at("steps")[1].at("exitCode"), 1);
        // The agreement to build is not one to program: each is asked for with its own commands.
        check(program({{"approve", {"echo built"}}}).at("status") == "approval");
        // Stopped as a build is, from the window.
        project(lasts);
        const auto began = std::chrono::steady_clock::now();
        Json       stopped;
        {
            std::jthread programming{[&] { stopped = program({{"approve", lasts}}); }};
            bool         asked = false;
            for (int tries = 0; tries < 400 && !asked; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds{25});
                asked = std::chrono::steady_clock::now() - began > std::chrono::milliseconds{500} && Json::parse(web.call("sf.build.stop")).at("stopping").get<bool>();
            }
            check(asked);
        }
        check(std::chrono::steady_clock::now() - began < std::chrono::seconds{15});
        checkEqual(stopped.at("status"), "stopped");
        // A project that names no such command has nothing to program.
        manifest(commands);
        checkEqual(rejection([&] { (void)bridge.program("{}"); }).code(), app::error_code::nothingToBuild);
    });

    then("a build that runs is stopped when it is asked to: its command is ended, and nothing is loaded", [&] {
        check(std::ranges::find(web.registered, std::string{"sf.build.stop"}) != web.registered.end());
        // No build runs: nothing to stop.
        check(Json::parse(web.call("sf.build.stop")) == Json({{"stopping", false}}));
#if defined(_WIN32)
        const std::vector<std::string> slow{"echo before", "ping -n 30 127.0.0.1 >nul", "echo never"};
#else
        const std::vector<std::string> slow{"echo before", "sleep 30", "echo never"};
#endif
        manifest(slow);
        const auto began = std::chrono::steady_clock::now();
        Json       stopped;
        {
            std::jthread building{[&] { stopped = build({{"approve", slow}}); }};
            // Asked once the build runs, a little into its second command.
            bool asked = false;
            for (int tries = 0; tries < 400 && !asked; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds{25});
                asked = std::chrono::steady_clock::now() - began > std::chrono::milliseconds{600} && Json::parse(web.call("sf.build.stop")).at("stopping").get<bool>();
            }
            check(asked);
        }
        check(std::chrono::steady_clock::now() - began < std::chrono::seconds{15});
        checkEqual(stopped.at("status"), "stopped");
        require(stopped.at("steps").size() == 2);
        checkEqual(stopped.at("steps")[0].at("exitCode"), 0);
        checkEqual(stopped.at("steps")[1].at("stopped"), true);
        checkEqual(stopped.at("steps")[1].at("timedOut"), false);
        check(stopped.at("loaded").is_null());
        // The build is over: nothing to stop any more, and the next one is not stopped by what was asked of this one.
        check(Json::parse(web.call("sf.build.stop")) == Json({{"stopping", false}}));
        // A build of the agent is not the window's to stop; one of the window that waits its turn behind it is: stopped
        // there, it runs nothing, and the agent's goes on until its client gives up.
        std::atomic<bool> abandoned{false};
        Json              ofAgent, queued;
        {
            std::jthread agent{[&] { ofAgent = Json::parse(bridge.build("{}", app::WebBridge<TestApp>::Builder::Agent, false, [&] { return abandoned.load(); })); }};
            std::this_thread::sleep_for(std::chrono::milliseconds{300});  // The agent has the turn
            check(Json::parse(web.call("sf.build.stop")) == Json({{"stopping", false}}));
            const auto asked = std::chrono::steady_clock::now();
            {
                std::jthread window{[&] { queued = build({{"approve", slow}}); }};
                bool         stopping = false;
                for (int tries = 0; tries < 400 && !stopping; ++tries) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{25});
                    stopping = Json::parse(web.call("sf.build.stop")).at("stopping").get<bool>();
                }
                check(stopping);
            }
            check(std::chrono::steady_clock::now() - asked < std::chrono::seconds{10});
            checkEqual(queued.at("status"), "stopped");
            check(queued.at("steps").empty());
            check(ofAgent.is_null());  // Still running
            abandoned = true;
        }
        checkEqual(ofAgent.at("status"), "stopped");
        require(ofAgent.at("steps").size() == 2);
        checkEqual(ofAgent.at("steps")[1].at("stopped"), true);
        // The other way round: a build of the agent that waits behind one of the window leaves the queue when its client
        // gives up, and the one of the window goes on until it is stopped.
        abandoned = false;
        Json waiting, ofWindow;
        {
            std::jthread window{[&] { ofWindow = build({{"approve", slow}}); }};
            std::this_thread::sleep_for(std::chrono::milliseconds{300});  // The window has the turn
            const auto left = std::chrono::steady_clock::now();
            {
                std::jthread agent{[&] { waiting = Json::parse(bridge.build("{}", app::WebBridge<TestApp>::Builder::Agent, false, [&] { return abandoned.load(); })); }};
                std::this_thread::sleep_for(std::chrono::milliseconds{200});
                abandoned = true;
            }
            check(std::chrono::steady_clock::now() - left < std::chrono::seconds{10});
            checkEqual(waiting.at("status"), "stopped");
            check(waiting.at("steps").empty());
            check(waiting.contains("emulation"));
            check(ofWindow.is_null());  // Still running
            check(Json::parse(web.call("sf.build.stop")) == Json({{"stopping", true}}));
        }
        checkEqual(ofWindow.at("status"), "stopped");
        manifest(commands);
        checkEqual(build({{"approve", commands}}).at("status"), "notLoaded");
    });

    then("a message names its file as the editor does: from the project, whatever the tool wrote; a file outside it has none", [&] {
        const auto inside  = (directory / "rtl" / "top.v").generic_string();
        const auto quote   = [](const std::string& text) {
#if defined(_WIN32)
            return "echo " + text;
#else
            return "echo '" + text + "'";
#endif
        };
        const std::vector<std::string> printed{quote(inside + ":3: ERROR: named by its whole path"), quote("./rtl/../rtl/top.v:4: Warning: named with a detour"),
                                               quote("../elsewhere/lib.v:5: Warning: outside the project"), quote("ERROR: without a place")};
        manifest(printed);
        const auto diagnostics = build({{"approve", printed}}).at("diagnostics");
        require(diagnostics.size() == 4);
        checkEqual(diagnostics[0].at("path"), "rtl/top.v");
        checkEqual(diagnostics[0].at("file"), inside);  // As the tool wrote it
        checkEqual(diagnostics[0].at("line"), 3);
        checkEqual(diagnostics[1].at("path"), "rtl/top.v");
        check(diagnostics[2].at("path").is_null());
        check(diagnostics[3].at("path").is_null());
        // The place of the project is a whole path: the page keeps by it what the person agreed to run.
        const auto root = Json::parse(web.call("sf.project")).at("root").get<std::string>();
        check(std::filesystem::path{root}.is_absolute());
        manifest(commands);
    });
    then("nothing runs before the commands are approved: the page is given them to show", [&] {
        const auto asked = build(Json::object());
        checkEqual(asked.at("status"), "approval");
        check(asked.at("commands") == Json(commands));
        check(!std::filesystem::exists(directory / "build"));
        // Approving other commands than those of the manifest is not approving these.
        checkEqual(build({{"approve", {"echo something else"}}}).at("status"), "approval");
        checkEqual(build({{"approve", "yes"}}).at("status"), "approval");
        check(!std::filesystem::exists(directory / "build"));
    });
    then("approved, they run; the chip of the project is not the one of the window: built, and nothing loaded", [&] {
        const auto built = build({{"approve", commands}});
        checkEqual(built.at("status"), "notLoaded");
        check(built.at("problem").get<std::string>().contains("targets gw1nsr-4c"));
        // The manifest the commands were those of comes with the outcome, as sf.project gives it.
        check(built.at("manifest") == Json::parse(web.call("sf.project")).at("manifest"));
        check(built.at("manifest").at("build") == Json(commands));
        check(built.at("loaded").is_null());
        check(std::filesystem::exists(directory / "build" / "top.json"));
        checkEqual(built.at("steps").size(), commands.size());
    });
    then("on the chip of the project, the design is loaded, and the message of the tool is a diagnostic", [&] {
        web.select("gw1nsr-4c");
        const auto built = build({{"approve", commands}});
        checkEqual(built.at("status"), "built");
        check(built.at("problem").is_null());
        check(built.at("loaded") == Json({{"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"}}));
        require(built.at("steps").size() == commands.size());
        checkEqual(built.at("steps")[0].at("exitCode"), 0);
        check(built.at("steps")[0].at("output").get<std::string>().contains("something to see"));
        require(built.at("diagnostics").size() == 1);
        check(built.at("diagnostics")[0] == Json({{"file", "rtl/blink.v"}, {"path", "rtl/blink.v"}, {"line", 4}, {"column", 0}, {"severity", "warning"}, {"message", "something to see"}}));
        check(built.at("toolchain").at("ready").is_boolean());
        // The chip runs the design of the project.
        const auto top = simulation.access([](core::Device& chip) { return std::string{dynamic_cast<fpga::Device&>(chip).design()->name()}; });
        checkEqual(top, std::string{"blink"});
    });
    then("a command that fails ends the build: the next ones do not run, and nothing is loaded", [&] {
        web.select("gw1nsr-4c");
        const std::vector<std::string> failing{"echo rtl/blink.v:9: ERROR: no such thing", "exit 7", commands.back()};
        manifest(failing);
        const auto failed = build({{"approve", failing}});
        checkEqual(failed.at("status"), "failed");
        checkEqual(failed.at("steps").size(), std::size_t{2});
        checkEqual(failed.at("steps")[1].at("exitCode"), 7);
        check(failed.at("loaded").is_null());
        checkEqual(failed.at("diagnostics")[0].at("severity"), "error");
        check(simulation.access([](core::Device& chip) { return dynamic_cast<fpga::Device&>(chip).design() == nullptr; }));
    });
    then("a design that does not fit is said, after a build that succeeded", [&] {
        web.select("gw1nsr-4c");
        { std::ofstream{directory / "tang-nano-4k.cst"} << "IO_LOC \"nothing\" 10;\n"; }
        const auto built = build({{"approve", commands}});
        checkEqual(built.at("status"), "notLoaded");
        check(built.at("problem").get<std::string>().contains("constraints/1"));
    });
    then("what a manifest names without a chip is not loaded, and that is said; a manifest that names nothing is just built", [&] {
        web.select("gw1nsr-4c");
        { std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"build", commands}, {"design", "build/top.json"},
                                                                {"constraints", "tang-nano-4k.cst"}}.dump(); }
        const auto nowhere = build({{"approve", commands}});
        checkEqual(nowhere.at("status"), "notLoaded");
        check(nowhere.at("problem").get<std::string>().contains("no chip"));
        { std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"build", commands}}.dump(); }
        const auto plain = build({{"approve", commands}});
        checkEqual(plain.at("status"), "built");
        check(plain.at("loaded").is_null());
        check(plain.at("problem").is_null());
    });
    then("what the design uses of the chip is read from the report the manifest names, and compared with what the chip holds", [&] {
        const auto reported = [&](const char* usage) {
            std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1},        {"environment", "fpga"},      {"board", "tang-nano-4k"},
                                                                   {"build", commands},         {"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"},
                                                                   {"usage", usage}}
                                                                  .dump();
            return build({{"approve", commands}});
        };
        { std::ofstream{directory / "usage.json", std::ios::binary} << source("tests/data/fpga/usage/ram.json"); }
        // The window shows a microcontroller: nothing is loaded, and the report is read all the same.
        const auto built = reported("usage.json");
        checkEqual(built.at("status"), "notLoaded");
        const auto& usage = built.at("usage");
        checkEqual(usage.at("file"), "usage.json");
        checkEqual(usage.at("written"), false);  // It was there before the build, whose commands write none: said
        check(usage.at("problem").is_null());
        checkEqual(usage.at("cells").at("SPX9"), 1);
        check(usage.at("resources") == Json::array({{{"name", "luts"}, {"used", 9}, {"available", 4608}, {"over", false}},
                                                     {{"name", "registers"}, {"used", 8}, {"available", 3456}, {"over", false}},
                                                     {{"name", "blockRams"}, {"used", 1}, {"available", 10}, {"over", false}},
                                                     {{"name", "plls"}, {"used", 0}, {"available", 2}, {"over", false}}}));
        // A report that is not there, or is not one, does not undo the build: it is said where the report would be.
        const auto absent = reported("reports/nothing.json");
        checkEqual(absent.at("status"), "notLoaded");
        check(std::filesystem::is_directory(directory / "reports"));  // Made for the command that would write it
        // Not through a link that leads out of the project: nothing is made there.
        const auto      elsewhere = std::filesystem::temp_directory_path() / "siliconforge-bridge-build-elsewhere";
        std::error_code linked;
        std::filesystem::remove_all(elsewhere);
        std::filesystem::create_directories(elsewhere);
        std::filesystem::create_directory_symlink(elsewhere, directory / "out", linked);
        if (!linked) {  // Windows makes a link only with the right to
            (void)reported("out/deep/usage.json");
            check(!std::filesystem::exists(elsewhere / "deep"));
        }
        std::filesystem::remove_all(elsewhere);
        check(absent.at("usage").at("cells").is_null());
        check(!absent.at("usage").at("problem").get<std::string>().empty());
        { std::ofstream{directory / "usage.json"} << "{}"; }
        check(reported("usage.json").at("usage").at("problem").get<std::string>().contains("num_cells_by_type"));
        // A manifest that names no report has none.
        manifest(commands);
        check(build({{"approve", commands}}).at("usage").is_null());
    });
    then("what place and route says of the design is read from the report the manifest names", [&] {
        const auto timed = [&](const char* timing) {
            std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1},        {"environment", "fpga"},      {"board", "tang-nano-4k"},
                                                                   {"build", commands},         {"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"},
                                                                   {"timing", timing}}
                                                                  .dump();
            return build({{"approve", commands}});
        };
        { std::ofstream{directory / "timing.json", std::ios::binary} << source("tests/data/fpga/timing/blink-tang-nano-4k.json"); }
        const auto built = timed("timing.json");
        checkEqual(built.at("status"), "notLoaded");  // The window shows a microcontroller: the report is read all the same
        const auto& timing = built.at("timing");
        checkEqual(timing.at("file"), "timing.json");
        checkEqual(timing.at("written"), false);  // Left there before the build: read, and said not to be its own
        check(timing.at("problem").is_null());
        require(timing.at("clocks").size() == 1);
        checkEqual(timing.at("clocks")[0].at("name"), "clk_IBUF_I_O");
        checkEqual(timing.at("clocks")[0].at("constraint"), 27.0);
        checkEqual(timing.at("clocks")[0].at("met"), true);
        check(timing.at("clocks")[0].at("achieved").get<double>() > 198.0);
        check(std::ranges::find(timing.at("placed"), Json({{"name", "DFF"}, {"used", 24}, {"available", 3456}, {"over", false}})) != timing.at("placed").end());
        check(built.at("usage").is_null());  // The manifest names no report of the synthesis
        // A report that is not there, or is the one of another tool, does not undo the build.
        const auto absent = timed("pnr/timing.json");
        check(absent.at("timing").at("clocks").empty());
        check(!absent.at("timing").at("problem").get<std::string>().empty());
        check(std::filesystem::is_directory(directory / "pnr"));  // Made for the command that would write it
        { std::ofstream{directory / "timing.json", std::ios::binary} << source("tests/data/fpga/usage/blink.json"); }
        check(timed("timing.json").at("timing").at("problem").get<std::string>().contains("fmax"));
        manifest(commands);
        check(build({{"approve", commands}}).at("timing").is_null());
    });
    then("a build that fails after having written its report still gives it; a report left by an earlier build is not its own", [&] {
        // Place and route fails when a clock misses the frequency asked of it, and has written which by then.
        { std::ofstream{directory / "prebuilt" / "timing.json", std::ios::binary} << R"({"fmax": {"clk": {"achieved": 81.25, "constraint": 100}}, "utilization": {}})"; }
#if defined(_WIN32)
        const std::vector<std::string> failing{"type prebuilt\\timing.json > build\\timing.json", "exit 1"};  // `copy` would keep the time of its source
#else
        const std::vector<std::string> failing{"cp prebuilt/timing.json build/timing.json", "exit 1"};
#endif
        const auto project = [&](const std::vector<std::string>& run) {
            std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1}, {"environment", "fpga"}, {"board", "tang-nano-4k"}, {"build", run},
                                                                   {"usage", "build/usage.json"}, {"timing", "build/timing.json"}}.dump();
        };
        project(failing);
        const auto failed = build({{"approve", failing}});
        checkEqual(failed.at("status"), "failed");
        require(failed.at("timing").is_object());
        checkEqual(failed.at("timing").at("written"), true);
        check(failed.at("timing").at("clocks")[0] == Json({{"name", "clk"}, {"achieved", 81.25}, {"constraint", 100.0}, {"met", false}}));
        check(failed.at("usage").is_null());  // This build wrote none
        check(failed.at("loaded").is_null());
        // Built again at once, the build fails before anything is written: the report is the one of the build before,
        // however recent, and nothing is said of it.
        const std::vector<std::string> first{"exit 1"};
        project(first);
        const auto early = build({{"approve", first}});
        checkEqual(early.at("status"), "failed");
        check(early.at("timing").is_null());
        // Written again by a build that fails, with the same content: it is this build's own.
        project(failing);
        check(build({{"approve", failing}}).at("timing").at("clocks").size() == 1);
        // A build that succeeds: a report it writes is its own, one it leaves as it was is read and said to be older.
        const std::vector<std::string> writes{failing.front()}, leaves{"echo nothing to do"};
        project(writes);
        checkEqual(build({{"approve", writes}}).at("timing").at("written"), true);
        project(leaves);
        const auto reused = build({{"approve", leaves}});
        checkEqual(reused.at("status"), "built");
        checkEqual(reused.at("timing").at("written"), false);
        check(reused.at("timing").at("clocks").size() == 1);
    });
    then("a project without a manifest, or without a command, has nothing to build; a wrong manifest is said", [&] {
        manifest({});
        checkEqual(rejection([&] { (void)bridge.build("{}"); }).code(), app::error_code::nothingToBuild);
        { std::ofstream{directory / "siliconforge.json"} << R"({"formatVersion": 1, "environment": "fpga", "board": "nothing", "build": ["echo"]})"; }
        const auto wrong = rejection([&] { (void)bridge.build("{}"); });
        checkEqual(wrong.code(), app::error_code::invalidProject);
        check(std::string{wrong.what()}.starts_with("/board: "));
        std::filesystem::remove(directory / "siliconforge.json");
        const auto none = rejection([&] { (void)bridge.build("{}"); });
        checkEqual(none.code(), app::error_code::nothingToBuild);
        check(std::string{none.what()}.contains("no manifest"));
    });
    std::error_code error;
    std::filesystem::remove_all(directory, error);
}};

const Scenario theSignalsOfADesignAreWatched{"The page watches signals of the design of an FPGA: they are listed, chosen and read as they change", {"app", "bridge", "fpga"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, ""};
    using Json = nlohmann::json;
    const auto source = [](const char* relative) {
        std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    const auto changes = [&](double epoch, double cursor) { return Json::parse(web.call("sf.design.changes", {Json{{"epoch", epoch}, {"cursor", cursor}}.dump()})); };

    // A microcontroller has no design: nothing to list, and nothing to watch.
    check(Json::parse(web.call("sf.design.signals")).at("signals").empty() && Json::parse(web.call("sf.design.signals")).at("watched").empty() &&
          Json::parse(web.call("sf.design.signals")).at("top").is_null());
    checkEqual(rejection([&] { web.call("sf.design.watch", {R"(["counter"])"}); }).code(), app::error_code::notAnFpga);

    web.select("gw1nsr-4c");
    // An FPGA without a design: nothing to list either, and a name is refused.
    check(Json::parse(web.call("sf.design.signals")).at("signals").empty());
    checkEqual(rejection([&] { web.call("sf.design.watch", {R"(["counter"])"}); }).code(), app::error_code::unknownSignal);

    web.loadCircuit("fpga-blink.json", circuit::builtinDescription("fpga-blink").dump());
    web.call("sf.loadDesign", {"blink.json", source("designs/blink/blink.json"), source("designs/blink/tang-nano-4k.cst")});
    const auto listed = Json::parse(web.call("sf.design.signals"));
    // The design the signals are those of: its top, and the number it was installed with.
    checkEqual(listed.at("top"), "blink");
    {
        // A port of the design says its direction and the pin the constraints placed it on; a signal inside has none.
        const auto named = [&](std::string_view name) {
            for (const auto& signal : listed.at("signals"))
                if (signal.at("name").get<std::string>() == name)
                    return signal;
            return Json{};
        };
        check(named("led").at("port") == Json({{"direction", "output"}, {"pins", {10}}}));
        check(named("clk").at("port") == Json({{"direction", "input"}, {"pins", {45}}}));
        check(named("key").at("port") == Json({{"direction", "input"}, {"pins", {15}}}));
        check(named("counter").is_object() && !named("counter").contains("port"));
        checkEqual(listed.at("limit"), 64);  // How many are watched at once, at most
    }
    const auto revision = listed.at("revision").get<unsigned>();
    check(revision > 0);
    {
        // Watched under that number, and refused under another: a choice listed for a design is not applied to the next.
        checkEqual(Json::parse(web.call("sf.design.watch", {Json{{"names", {"led"}}, {"revision", revision}}.dump()})).at("watched"), Json::array({"led"}));
        checkEqual(rejection([&] { web.call("sf.design.watch", {Json{{"names", {"led"}}, {"revision", revision + 1}}.dump()}); }).code(), app::error_code::unknownSignal);
        checkEqual(Json::parse(web.call("sf.design.signals")).at("watched"), Json::array({"led"}));  // The refusal changed nothing
        // The capture names the design too.
        checkEqual(changes(-1, 0).at("top"), "blink");
        checkEqual(changes(-1, 0).at("revision").get<unsigned>(), revision);
        web.call("sf.design.watch", {"[]"});
    }
    const auto named  = [&](std::string_view name) {
        return std::ranges::find_if(listed.at("signals"), [&](const Json& signal) { return signal.at("name").get<std::string>() == name; });
    };
    require(named("counter") != listed.at("signals").end());
    checkEqual(named("counter")->at("width"), 24);
    checkEqual(named("counter")->at("hidden"), false);
    require(named("led") != listed.at("signals").end());
    check(listed.at("watched").empty());

    then("what is asked wrongly is refused whole, and nothing is watched", [&] {
        const auto unknown = rejection([&] { web.call("sf.design.watch", {R"(["counter", "nothing"])"}); });
        checkEqual(unknown.code(), app::error_code::unknownSignal);
        check(std::string{unknown.what()}.starts_with("nothing: "));
        checkEqual(rejection([&] { web.call("sf.design.watch", {R"(["counter", "counter"])"}); }).code(), app::error_code::unknownSignal);
        checkEqual(rejection([&] { web.call("sf.design.watch", {R"({"counter": 1})"}); }).code(), app::error_code::unknownSignal);
        Json many = Json::array();
        for (int index = 0; index < 65; ++index)
            many.push_back("counter");
        checkEqual(rejection([&] { web.call("sf.design.watch", {many.dump()}); }).code(), app::error_code::overLimit);
        check(Json::parse(web.call("sf.design.signals")).at("watched").empty());
    });

    then("a trigger holds the capture on a change of a watched signal, and stops it half of what it holds later", [&] {
        // Refused for a signal that is not watched, and for an edge that is none of the three.
        web.call("sf.design.watch", {R"(["counter", "led"])"});
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"({"signal": "nothing"})"}); }).code(), app::error_code::unknownSignal);
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "sideways"})"}); }).code(), app::error_code::unknownSignal);
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"(["counter"])"}); }).code(), app::error_code::unknownSignal);
        simulation.access([](core::Device& chip) { chip.reset(); });
        auto held = changes(-1, 0);
        check(held.at("trigger").is_null() && held.at("triggered").is_null());
        checkEqual(held.at("stopped"), false);
        check(Json::parse(web.call("sf.design.trigger", {R"({"signal": "counter"})"})) == Json({{"trigger", {{"signal", "counter"}, {"edge", "rising"}}}}));
        // The counter leaves zero at the first rising edge of the clock, the cycle 1: the third change of the capture.
        simulation.access([](core::Device& chip) { chip.run(6); });
        held = changes(-1, 0);
        check(held.at("trigger") == Json({{"signal", "counter"}, {"edge", "rising"}}));
        checkEqual(held.at("triggered").at("cycle"), 1);
        checkEqual(held.at("triggered").at("change"), 2);
        checkEqual(held.at("stopped"), false);  // It goes on for half of what it holds
        // Half of the changes it holds later, it has stopped: the last one is the counter at the cycle 262145, and the
        // design that runs on adds nothing.
        simulation.access([](core::Device& chip) { chip.run(600'000); });
        const auto latest = [&] { return Json::parse(web.call("sf.design.changes", {Json{{"epoch", held.at("epoch")}, {"cursor", 0}, {"tail", true}}.dump()})); };
        auto last = latest();
        checkEqual(last.at("stopped"), true);
        checkEqual(last.at("changes").back()[0].get<std::uint64_t>(), std::uint64_t{2 * (2 + app::WebBridge<TestApp>::maxWatchedChanges / 2) - 3});
        simulation.access([](core::Device& chip) { chip.run(1000); });
        check(latest().at("changes").back() == last.at("changes").back());
        // Armed again, it records again; an empty signal disarms.
        check(Json::parse(web.call("sf.design.trigger", {R"({"signal": ""})"})).at("trigger").is_null());
        simulation.access([](core::Device& chip) { chip.run(10); });
        last = latest();
        check(last.at("triggered").is_null());
        checkEqual(last.at("stopped"), false);
        check(last.at("changes").back()[0].get<std::uint64_t>() > 600'000);
        // Another choice of signals is another capture: it has no trigger.
        web.call("sf.design.trigger", {R"({"signal": "led", "edge": "change"})"});
        web.call("sf.design.watch", {R"(["led"])"});
        check(changes(-1, 0).at("trigger").is_null());
        web.call("sf.design.watch", {R"(["counter", "led"])"});
        // A value of the signal can be waited for: given as a number, or as a text in hexadecimal, binary or decimal,
        // and said back in hexadecimal. One that is no value, or does not fit the signal, is refused.
        check(Json::parse(web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": 42})"})) ==
              Json({{"trigger", {{"signal", "counter"}, {"edge", "equals"}, {"value", "0x00002A"}}}}));
        for (const char* same : {R"("0x2a")", R"("0b101010")", R"("42")", R"("0x00000000002A")"})
            checkEqual(Json::parse(web.call("sf.design.trigger", {std::string{R"({"signal": "counter", "edge": "equals", "value": )"} + same + "}"})).at("trigger").at("value"),
                       "0x00002A");
        checkEqual(Json::parse(web.call("sf.design.trigger", {R"({"signal": "led", "edge": "equals", "value": 1})"})).at("trigger").at("value"), "0x1");
        // A decimal is read at any width: the largest value of the counter, and one more, which does not fit it.
        checkEqual(Json::parse(web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": "16777215"})"})).at("trigger").at("value"), "0xFFFFFF");
        checkEqual(Json::parse(web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": "0"})"})).at("trigger").at("value"), "0x000000");
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": "16777216"})"}); }).code(), app::error_code::unknownSignal);
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": "340282366920938463463374607431768211456"})"}); }).code(),
                   app::error_code::unknownSignal);
        checkEqual(rejection([&] { web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": ""})"}); }).code(), app::error_code::unknownSignal);
        for (const char* wrong : {R"({"signal": "counter", "edge": "equals"})", R"({"signal": "counter", "edge": "equals", "value": "0x1000000"})",
                                  R"({"signal": "counter", "edge": "equals", "value": "forty"})", R"({"signal": "counter", "edge": "equals", "value": -1})",
                                  R"({"signal": "led", "edge": "equals", "value": 2})", R"({"signal": "counter", "edge": "equals", "value": "0xZZ"})"})
            checkEqual(rejection([&] { web.call("sf.design.trigger", {wrong}); }).code(), app::error_code::unknownSignal);
        // The capture is held when the counter takes the value, and says which it waited for.
        simulation.access([](core::Device& chip) { chip.reset(); });
        (void)web.call("sf.design.trigger", {R"({"signal": "counter", "edge": "equals", "value": "0x5"})"});
        simulation.access([](core::Device& chip) { chip.run(8); });  // Four rising edges: the counter is at 4
        auto waited = changes(-1, 0);
        check(waited.at("trigger") == Json({{"signal", "counter"}, {"edge", "equals"}, {"value", "0x000005"}}));
        check(waited.at("triggered").is_null());
        simulation.access([](core::Device& chip) { chip.run(2); });  // The fifth
        waited = changes(-1, 0);
        checkEqual(waited.at("triggered").at("cycle"), 9);
    });

    then("the signals chosen are recorded from where they are, and read by a cursor", [&] {
        check(Json::parse(web.call("sf.design.watch", {R"(["counter", "led"])"})) == Json({{"watched", {"counter", "led"}}}));
        auto read = changes(-1, 0);
        check(read.at("signals") == Json::array({{{"name", "counter"}, {"width", 24}}, {{"name", "led"}, {"width", 1}}}));
        checkEqual(read.at("clockHz"), 54'000'000);
        checkEqual(read.at("first"), 0);
        // Where they start from: the counter at zero, the LED off.
        require(read.at("changes").size() == 2);
        check(read.at("changes")[0] == Json::array({0, 0, std::string(24, '0')}));
        check(read.at("changes")[1] == Json::array({0, 1, "0"}));
        const auto epoch = read.at("epoch").get<double>();
        const auto next  = read.at("next").get<double>();
        checkEqual(next, 2.0);
        // Three rising edges of the 27 MHz clock, at the cycles 1, 3 and 5: the counter takes three values.
        simulation.access([](core::Device& chip) { chip.run(6); });
        read = changes(epoch, next);
        checkEqual(read.at("epoch").get<double>(), epoch);
        checkEqual(read.at("now"), 6);
        require(read.at("changes").size() == 3);
        check(read.at("changes")[0] == Json::array({1, 0, std::string(23, '0') + "1"}));
        check(read.at("changes")[2] == Json::array({5, 0, std::string(22, '0') + "11"}));
        check(changes(epoch, read.at("next").get<double>()).at("changes").empty());
        // The VCD of what is held: the two signals, and the counter at its third value.
        const auto vcd = web.call("sf.design.vcd");
        check(vcd.contains("$var wire 24 ! counter [23:0] $end\n"));
        check(vcd.contains("$var wire 1 \" led $end\n"));
        check(vcd.contains("b" + std::string(22, '0') + "11 !\n"));

        // A reader far behind: 40 000 more edges, more changes than one call returns. It is given the next ones, or,
        // when it asks for the tail, the latest ones.
        simulation.access([](core::Device& chip) { chip.run(80'000); });
        const auto behind = changes(epoch, 5);
        checkEqual(behind.at("from"), 5);
        checkEqual(behind.at("changes").size(), std::size_t{16 * 1024});
        checkEqual(behind.at("next"), 5 + 16 * 1024);
        const auto tail = Json::parse(web.call("sf.design.changes", {Json{{"epoch", epoch}, {"cursor", 5}, {"tail", true}}.dump()}));
        checkEqual(tail.at("changes").size(), std::size_t{16 * 1024});
        checkEqual(tail.at("next"), 40'005);  // The two starting values, then one change of the counter an edge
        checkEqual(tail.at("from"), 40'005 - 16 * 1024);
        // What the signals were worth just before: the counter one edge earlier than the first change given, the LED
        // still off, as it has been from the start.
        check(tail.at("values") == Json::array({"000000000101110001000011", "0"}));  // 23 619: 40 003 - 16 384
        check(tail.at("changes").front() == Json::array({80'005 - 2 * (16 * 1024 - 1), 0, "000000000101110001000100"}));
        check(behind.at("values") == Json::array({"000000000000000000000011", "0"}));  // Before the change 5: the third edge
        check(tail.at("changes").back() == Json::array({80'005, 0, "000000001001110001000011"}));  // 40 003 at the last edge
        read["next"] = tail.at("next");

        // A reset starts another capture: a reader with the old epoch gets it from its first change.
        web.reset();
        read = changes(epoch, read.at("next").get<double>());
        check(read.at("epoch").get<double>() != epoch);
        checkEqual(read.at("first"), 0);
        require(read.at("changes").size() == 2);
        check(read.at("changes")[0] == Json::array({0, 0, std::string(24, '0')}));

        // Another design: the signals it still has are watched on, the others are forgotten.
        const auto before = read.at("epoch").get<double>();
        web.call("sf.loadDesign", {"hello.json", source("designs/hello/hello.json"), source("designs/hello/tang-nano-4k.cst")});
        const auto after = Json::parse(web.call("sf.design.signals"));
        check(after.at("watched") == Json::array({"led"}));
        read = changes(before, 0);
        check(read.at("epoch").get<double>() != before);
        check(read.at("signals") == Json::array({{{"name", "led"}, {"width", 1}}}));

        // Nothing watched any more: nothing is recorded, and the chip of another family forgets the choice.
        check(Json::parse(web.call("sf.design.watch", {"[]"})) == Json({{"watched", Json::array()}}));
        check(changes(-1, 0).at("changes").empty());
        web.call("sf.design.watch", {R"(["led"])"});
        web.select("atmega328p");
        check(Json::parse(web.call("sf.design.signals")).at("signals").empty() && Json::parse(web.call("sf.design.signals")).at("watched").empty() &&
          Json::parse(web.call("sf.design.signals")).at("top").is_null());
    });
}};

const Scenario aDescriptionAndAChipLargerThan{"A description and a chip larger than 64 KiB cross the bridge functions", {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    auto description = mcu::builtinDescription("atmega328p");
    const std::string name(100 * 1024, 'n');
    description["name"] = name;
    requireNothrow([&] { web.loadMcu(description.dump()); });
    const auto chip = web.chip();
    check(chip.size() > 64 * 1024);
    check(chip.contains(name));
}};

const Scenario theBridgePlugsTheChipInA{"The bridge plugs the chip in a circuit and pushes the state of its components", {"app", "bridge", "circuit"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo"};
    const auto view = nlohmann::json::parse(web.circuit());
    checkEqual(view.at("id"), "arduino-demo");
    checkEqual(view.at("components").size(), 7);
    const auto builtin = web.circuits();
    check(std::ranges::find(builtin, std::string{"seven-segment"}) != builtin.end());

    auto frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    require(frames->waitFor(1).size() >= 1);
    auto state = nlohmann::json::parse(frames->waitFor(1).front());
    checkEqual(state.at("components").at("led-d13").at("brightness"), 0.0);
    checkEqual(state.at("components").at("button-d2").at("pressed"), false);
    check(state.at("shorts").empty());
    const auto revision = state.at("circuitRevision").get<unsigned>();

    webfront::bdd::section("an interaction goes through the electrical model", [&] {
        web.setComponent("button-d2", "pressed", 1);
        checkEqual(simulation.access([](core::Device& mcu) { return mcu.pin("D2")->state(); }), PinState::Low);
        web.setComponent("pot-a0", "position", 0.5);
        check(simulation.access([](core::Device& mcu) { return mcu.pin("A0")->voltage(5.0); }) == approx(2.5).margin(1e-3));

        checkEqual(rejection([&] { web.setComponent("no-such-part", "pressed", 1); }).code(), app::error_code::unknownComponent);
        checkEqual(rejection([&] { web.setComponent("button-d2", "depth", 1); }).code(), app::error_code::unknownComponent);
        checkEqual(rejection([&] { web.setComponent("led-d13", "brightness", 1); }).code(), app::error_code::invalidValue);
        const auto bounds = rejection([&] { web.setComponent("pot-a0", "position", 2); });
        checkEqual(bounds.code(), app::error_code::invalidValue);
        check(std::string{bounds.what()}.contains("out of bounds"));
    });
    webfront::bdd::section("a component moved by the user rebuilds the circuit and keeps what the user set", [&] {
        web.setComponent("pot-a0", "position", 0.5);
        web.moveComponent("r-d13", R"({"a": "i15", "b": "i22"})");
        web.moveComponent("wire-7", R"({"from": "b10"})");
        const auto moved = nlohmann::json::parse(web.circuit());
        checkEqual(moved.at("id"), "arduino-demo");
        checkEqual(moved.at("components")[1].at("at"), nlohmann::json{{"a", "i15"}, {"b", "i22"}});
        checkEqual(moved.at("wires")[6].at("from"), "b10");
        checkEqual(moved.at("types").at("resistor").at("footprint").at("maximum"), 12);
        checkEqual(moved.at("types").at("wire").at("footprint").at("maximum"), 24);
        check(simulation.access([](core::Device& mcu) { return mcu.pin("A0")->voltage(5.0); }) == approx(2.5).margin(1e-3));
        const auto count = frames->waitFor(0).size();
        check(nlohmann::json::parse(frames->waitFor(count + 2).back()).at("circuitRevision").get<unsigned>() > revision);

        const auto tooLong = rejection([&] { web.moveComponent("r-d13", R"({"b": "i28"})"); });
        checkEqual(tooLong.code(), app::error_code::invalidPlacement);
        check(std::string{tooLong.what()}.starts_with("/components/1/at: "));
        checkEqual(rejection([&] { web.moveComponent("no-such-part", R"({"a": "h1"})"); }).code(), app::error_code::unknownComponent);
        checkEqual(rejection([&] { web.moveComponent("r-d13", "{"); }).code(), app::error_code::invalidPlacement);
        checkEqual(nlohmann::json::parse(web.circuit()).at("components")[1].at("at").at("b"), "i22");
    });
    webfront::bdd::section("another circuit is selected, or loaded from its text", [&] {
        web.selectCircuit("led-buttons");
        checkEqual(nlohmann::json::parse(web.circuit()).at("id"), "led-buttons");
        auto mine    = circuit::builtinDescription("led-buttons");
        mine["name"] = "Mine";
        web.loadCircuit("mine.json", mine.dump());
        checkEqual(nlohmann::json::parse(web.circuit()).at("name"), "Mine");
        const auto count = frames->waitFor(0).size();
        state            = nlohmann::json::parse(frames->waitFor(count + 2).back());
        check(state.at("circuitRevision").get<unsigned>() > revision);
        check(state.at("components").contains("led-d9"));
    });
    webfront::bdd::section("an invalid circuit is refused with its JSON path and the current one stays", [&] {
        auto broken = circuit::builtinDescription("led-buttons");
        broken["components"][1]["properties"]["resistance"] = -5;
        const auto invalid = rejection([&] { web.loadCircuit("broken.json", broken.dump()); });
        checkEqual(invalid.code(), app::error_code::invalidCircuit);
        check(std::string{invalid.what()}.starts_with("/components/1/properties/resistance: "));
        checkEqual(rejection([&] { web.loadCircuit("text.json", "{"); }).code(), app::error_code::invalidCircuit);
        checkEqual(rejection([&] { web.selectCircuit("no-such-circuit"); }).code(), app::error_code::unknownCircuit);
        auto elsewhere             = circuit::builtinDescription("led-buttons");
        elsewhere["chip"]["mcu"]   = "no-such-mcu";
        const auto unknownMcu = rejection([&] { web.loadCircuit("elsewhere.json", elsewhere.dump()); });
        check(std::string{unknownMcu.what()}.starts_with("/chip/mcu: "));
        checkEqual(nlohmann::json::parse(web.circuit()).at("id"), "arduino-demo");
    });
    webfront::bdd::section("a chip the circuit was not made for gets a bare board", [&] {
        auto other    = mcu::builtinDescription("atmega328p");
        other["name"] = "Another chip";
        web.loadMcu(other.dump());
        checkEqual(web.circuit(), "null");
        web.select("atmega328p");
        checkEqual(nlohmann::json::parse(web.circuit()).at("id"), "arduino-demo");
    });
}};

const Scenario editsOfTheCircuitAreAppliedHotAndUndone{"Edits of the circuit are applied without stopping the chip, and undone", {"app", "bridge", "circuit", "edit"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("led-buttons"), "led-buttons"};
    auto frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    const auto lastFrame = [&] {
        const auto count = frames->waitFor(0).size();
        return nlohmann::json::parse(frames->waitFor(count + 2).back());
    };
    // A firmware that drives D13 (PB5) high and stays: sbi DDRB,5; sbi PORTB,5; rjmp .-2
    const std::string high = ":06000000259A2D9AFFCFA6\n:00000001FF\n";
    web.loadFirmware("high.hex", {high.begin(), high.end()});
    const auto runSome = [&] { simulation.access([](core::Device& mcu) { mcu.run(1000); }); };

    given("a button held down and no LED on D13", [&] {
        web.setComponent("button-d2", "pressed", 1);
        runSome();
        const auto before = web.circuit();
        auto       state  = lastFrame();
        checkEqual(state.at("canUndo"), false);
        checkEqual(state.at("canRedo"), false);
        when("an LED and its resistor are added on D13, then a wire to ground", [&] {
            auto added = nlohmann::json::parse(web.circuitEdit(R"({"op":"batch","operations":[
                {"op":"add","type":"resistor","at":{"a":"g15","b":"g21"},"properties":{"resistance":220}},
                {"op":"add","type":"led","at":{"anode":"i21","cathode":"i22"}}]})"));
            checkEqual(added.at("created"), nlohmann::json{"resistor-1", "led-1"});
            const auto wired = nlohmann::json::parse(web.circuitEdit(R"({"op":"addWire","from":"j22","to":"T-22","color":"black"})"));
            checkEqual(wired.at("created"), nlohmann::json{"wire-10"});
            check(wired.at("revision").get<unsigned>() > added.at("revision").get<unsigned>());
            runSome();
            then("the LED lights at once, the button is still held, and there is something to undo", [&] {
                state = lastFrame();
                check(state.at("components").at("led-1").at("brightness").get<double>() > 0.5);
                checkEqual(state.at("components").at("button-d2").at("pressed"), true);
                checkEqual(state.at("canUndo"), true);
                checkEqual(state.at("canRedo"), false);
                checkEqual(simulation.access([](core::Device& mcu) { return mcu.pin("D2")->state(); }), PinState::Low);
            });
            then("two undos give the circuit and the button of before, and two redos the LED again", [&] {
                (void)web.circuitUndo();
                (void)web.circuitUndo();
                checkEqual(web.circuit(), before);
                checkEqual(simulation.access([](core::Device& mcu) { return mcu.pin("D2")->state(); }), PinState::Low);
                state = lastFrame();
                checkEqual(state.at("components").at("button-d2").at("pressed"), true);
                check(!state.at("components").contains("led-1"));
                checkEqual(state.at("canUndo"), false);
                checkEqual(state.at("canRedo"), true);
                const auto nothing = nlohmann::json::parse(web.circuitUndo());  // Nothing left: no change, no error.
                checkEqual(nothing.at("revision"), nlohmann::json::parse(web.circuitUndo()).at("revision"));

                (void)web.circuitRedo();
                (void)web.circuitRedo();
                runSome();
                state = lastFrame();
                check(state.at("components").at("led-1").at("brightness").get<double>() > 0.5);
                checkEqual(state.at("canRedo"), false);
            });
            then("an edit after an undo forgets what could be redone", [&] {
                (void)web.circuitUndo();
                (void)web.circuitEdit(R"({"op":"setProperty","id":"r-d9","name":"resistance","value":330})");
                checkEqual(lastFrame().at("canRedo"), false);
            });
        });
    });
    when("an edit is refused", [&] {
        const auto before = web.circuit();
        then("an unknown id, a broken rule and malformed text each have their code, and the circuit stays", [&] {
            checkEqual(rejection([&] { (void)web.circuitEdit(R"({"op":"remove","ids":["flux"]})"); }).code(), app::error_code::unknownComponent);
            const auto taken = rejection([&] { (void)web.circuitEdit(R"({"op":"addWire","from":"h19","to":"T-19"})"); });
            checkEqual(taken.code(), app::error_code::invalidEdit);
            check(std::string{taken.what()}.starts_with("/wires/9/from: "));
            const auto unknown = rejection([&] { (void)web.circuitEdit(R"({"op":"fly"})"); });
            checkEqual(unknown.code(), app::error_code::invalidEdit);
            check(std::string{unknown.what()}.starts_with("/op: "));
            checkEqual(rejection([&] { (void)web.circuitEdit("{"); }).code(), app::error_code::invalidEdit);
            checkEqual(web.circuit(), before);
        });
    });
    when("a probe holds D7 high and the circuit is edited", [&] {
        require(web.setPin("D7", 1));
        const auto epoch = lastFrame().at("circuitEpoch");
        (void)web.circuitEdit(R"({"op":"setProperty","id":"r-d9","name":"resistance","value":470})");
        then("the probe is still there, and the page is told to keep its own (same circuit epoch)", [&] {
            checkEqual(simulation.access([](core::Device& mcu) { return mcu.pin("D7")->state(); }), PinState::High);
            checkEqual(lastFrame().at("circuitEpoch"), epoch);
        });
        then("another circuit chosen starts a new epoch, and the page forgets its probes", [&] {
            web.selectCircuit("led-buttons");
            check(lastFrame().at("circuitEpoch") != epoch);
        });
    });
    when("a move of sf.component.move is undone like any edit", [&] {
        web.moveComponent("r-d9", R"({"b": "h23"})");
        (void)web.circuitUndo();
        checkEqual(nlohmann::json::parse(web.circuit()).at("components")[1].at("at").at("b"), "h24");
    });
    when("201 edits are made, then 201 undos", [&] {
        web.selectCircuit("led-buttons");  // A new history
        std::vector<unsigned> revisions;
        for (int i = 0; i < 201; ++i)
            (void)web.circuitEdit(std::format(R"({{"op":"setProperty","id":"r-d9","name":"resistance","value":{}}})", 1000 + i));
        for (int i = 0; i < 201; ++i)
            revisions.push_back(nlohmann::json::parse(web.circuitUndo()).at("revision").get<unsigned>());
        then("the last 200 are undone, and the 201st undo does nothing", [&] {
            checkEqual(nlohmann::json::parse(web.circuit()).at("components")[1].at("properties").at("resistance"), 1000);
            check(revisions[199] > revisions[198]);
            checkEqual(revisions[200], revisions[199]);
            checkEqual(lastFrame().at("canUndo"), false);
        });
    });
}};

const Scenario aBurstOfEditsIsUndoneAtOnce{"A burst of changes of one field is undone at once, and a part renamed keeps what is set on it", {"app", "bridge", "circuit", "edit"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("led-buttons"), "led-buttons"};
    auto frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    const auto lastFrame = [&] {
        const auto count = frames->waitFor(0).size();
        return nlohmann::json::parse(frames->waitFor(count + 2).back());
    };
    const auto resistance = [&] { return nlohmann::json::parse(web.circuit()).at("components")[1].at("properties").at("resistance"); };
    const auto set        = [](int value) { return std::format(R"({{"op":"setProperty","id":"r-d9","name":"resistance","value":{}}})", value); };

    given("the resistor of D9 at 220 ohms", [&] {
        const auto before = web.circuit();
        when("it goes to 330, then 470 and 1000 joining the first edit", [&] {
            auto revision = nlohmann::json::parse(web.circuitEdit(set(330))).at("revision").get<double>();
            for (const int value : {470, 1000})
                revision = nlohmann::json::parse(web.circuitAmend(set(value), revision)).at("revision").get<double>();
            then("the circuit has the last value, and one undo gives back the first", [&] {
                checkEqual(resistance(), 1000);
                (void)web.circuitUndo();
                checkEqual(web.circuit(), before);
                checkEqual(lastFrame().at("canUndo"), false);
            });
        });
        when("an undo comes between, or the revision is not the last one", [&] {
            const auto first = nlohmann::json::parse(web.circuitEdit(set(330))).at("revision").get<double>();
            (void)web.circuitEdit(set(470));
            (void)web.circuitAmend(set(1000), first);  // Another edit came after `first`: an edit of its own.
            then("each is an edit of its own", [&] {
                (void)web.circuitUndo();
                checkEqual(resistance(), 470);
                (void)web.circuitUndo();
                checkEqual(resistance(), 330);
                (void)web.circuitUndo();
                checkEqual(web.circuit(), before);
            });
        });
    });
    given("a button held down", [&] {
        web.setComponent("button-d2", "pressed", 1);
        when("it is renamed, then the rename undone", [&] {
            (void)web.circuitEdit(R"({"op":"rename","id":"button-d2","to":"start"})");
            then("it is still held under its new id, then under its old one", [&] {
                checkEqual(lastFrame().at("components").at("start").at("pressed"), true);
                (void)web.circuitUndo();
                checkEqual(lastFrame().at("components").at("button-d2").at("pressed"), true);
            });
        });
        when("a batch renames it and adds a part, then the rename is joined by another one", [&] {
            const auto first = nlohmann::json::parse(web.circuitEdit(R"({"op":"batch","operations":[{"op":"rename","id":"button-d2","to":"start"},
                {"op":"add","type":"resistor","at":{"a":"g15","b":"g21"}}]})")).at("revision").get<double>();
            (void)web.circuitAmend(R"({"op":"rename","id":"start","to":"go"})", first);
            then("it is still held under its last id, and under its first one after a single undo", [&] {
                checkEqual(lastFrame().at("components").at("go").at("pressed"), true);
                (void)web.circuitUndo();
                checkEqual(lastFrame().at("components").at("button-d2").at("pressed"), true);
                (void)web.circuitRedo();
                checkEqual(lastFrame().at("components").at("go").at("pressed"), true);
                (void)web.circuitUndo();
            });
        });
        when("a batch removes it and gives its id to the other button by a rename", [&] {
            (void)web.circuitEdit(R"({"op":"batch","operations":[{"op":"remove","ids":["button-d2"]},
                {"op":"rename","id":"button-d3","to":"button-d2"}]})");
            then("the other button is not held: what was set on the removed one is gone with it", [&] {
                checkEqual(lastFrame().at("components").at("button-d2").at("pressed"), false);
                (void)web.circuitUndo();
                web.setComponent("button-d2", "pressed", 1);  // A part removed comes back as it was described
            });
        });
        when("a batch removes it and adds another button in its place", [&] {
            (void)web.circuitEdit(R"({"op":"batch","operations":[{"op":"remove","ids":["button-d2"]},
                {"op":"add","id":"other","type":"push-button","at":{"a":"c4","b":"c2"}}]})");
            then("the new button is not held", [&] {
                checkEqual(lastFrame().at("components").at("other").at("pressed"), false);
                (void)web.circuitUndo();
            });
        });
        when("a batch renames it and moves it", [&] {
            (void)web.circuitEdit(R"({"op":"batch","operations":[{"op":"rename","id":"button-d2","to":"start"},
                {"op":"move","id":"start","holes":{"a":"c5","b":"c3"}}]})");
            then("it is still held, and after the undo of the batch too", [&] {
                checkEqual(lastFrame().at("components").at("start").at("pressed"), true);
                (void)web.circuitUndo();
                checkEqual(lastFrame().at("components").at("button-d2").at("pressed"), true);
            });
        });
    });
}};

const Scenario aFirstEditOnABareBoardMakesACircuit{"A first edit on a bare board makes a circuit, and its undo the bare board again", {"app", "bridge", "circuit", "edit"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, "", "atmega328p"};
    checkEqual(web.circuit(), "null");
    const auto added = nlohmann::json::parse(web.circuitEdit(R"({"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"}})"));
    checkEqual(added.at("created"), nlohmann::json{"led-1"});
    const auto plugged = nlohmann::json::parse(web.circuit());
    checkEqual(plugged.at("board").at("columns"), 30);
    checkEqual(plugged.at("chip").at("column"), 9);
    checkEqual(plugged.at("components").size(), 1);
    (void)web.circuitUndo();
    checkEqual(web.circuit(), "null");
    // A first part on a leg of the chip is refused: the chip sits from column 9, its legs in e9 to e22 and f9 to f22.
    const auto onLeg = rejection([&] { (void)web.circuitEdit(R"({"op":"add","type":"led","at":{"anode":"e10","cathode":"e11"}})"); });
    checkEqual(onLeg.code(), app::error_code::invalidEdit);
    check(std::string{onLeg.what()}.contains("e10"));
    checkEqual(web.circuit(), "null");
    (void)web.circuitRedo();
    checkEqual(nlohmann::json::parse(web.circuit()).at("components").size(), 1);
}};

const Scenario anEditKeepsTheSettingsOfAGenerator{"An edit keeps the settings of a signal generator, whatever their order", {"app", "bridge", "circuit", "edit"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("generator-demo"), "generator-demo"};
    auto frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    given("a 100 kHz square wave, a frequency the default sine cannot step", [&] {
        web.setComponent("gbf", "waveform", 1);
        web.setComponent("gbf", "frequency", 100000);
        when("an unrelated part is edited", [&] {
            (void)web.circuitEdit(R"({"op":"setProperty","id":"r-d13","name":"resistance","value":330})");
            then("the generator still makes its square wave at 100 kHz", [&] {
                const auto count = frames->waitFor(0).size();
                const auto state = nlohmann::json::parse(frames->waitFor(count + 2).back());
                checkEqual(state.at("components").at("gbf").at("waveform"), 1);
                checkEqual(state.at("components").at("gbf").at("frequency"), 100000);
            });
        });
    });
}};

const Scenario theCircuitOfAnExampleIsShownWithoutLoadingIt{"The circuit of an example is told without loading it", {"app", "bridge"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    checkEqual(web.circuit(), "null");
    const auto cycles = simulation.access([](core::Device& mcu) { return mcu.cycles(); });
    // Every example: the package of its microcontroller and its circuit, with its parts: those of the breadboard, or
    // those soldered on the board of the chip (the Tang Nano 9K of fpga_blink_9k has nothing on its breadboard, #343).
    for (const auto& example : nlohmann::json::parse(web.call("sf.examples"))) {
        const auto view = nlohmann::json::parse(web.call("sf.example.view", {example.at("id").get<std::string>()}));
        checkEqual(view.at("circuit").at("id"), example.at("circuit"));
        check(view.at("chip").at("pins").size() > 0);
        const auto& shown    = view.at("circuit");
        const auto  soldered = shown.contains("chipBoard") && shown.at("chipBoard").is_object() && shown.at("chipBoard").contains("components")
                                   ? shown.at("chipBoard").at("components").size() : std::size_t{0};
        check(shown.at("components").size() + soldered > 0);
    }
    // Nothing of the emulation changed: no circuit plugged, no cycle run.
    checkEqual(web.circuit(), "null");
    checkEqual(simulation.access([](core::Device& mcu) { return mcu.cycles(); }), cycles);
    checkEqual(rejection([&] { (void)web.call("sf.example.view", {"no-such-example"}); }).code(), app::error_code::unknownExample);
}};

const Scenario anExampleLoadsItsCircuitAndIts{"An example loads its circuit and its firmware, and the capture restarts with it",
                                              {"app", "bridge", "instruments"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    checkEqual(web.circuit(), "null");
    checkEqual(rejection([&] { web.loadExample("no-such-example"); }).code(), app::error_code::unknownExample);

    const auto before = std::get<0>(web.signals(-1, 0));
    web.loadExample("blink");
    simulation.pause();
    checkEqual(nlohmann::json::parse(web.circuit()).at("id"), "arduino-demo");

    // 1.6 simulated seconds of blink: D13 rises at once, falls after 0.5 s, rises after 1 s, falls after 1.5 s.
    simulation.access([](core::Device& mcu) { mcu.run(mcu.cyclesFor(std::chrono::milliseconds{1600}) - mcu.cycles()); });
    const auto [epoch, first, next, now, at, channel, volts, state] = web.signals(-1, 0);
    check(epoch > before);
    checkEqual(first, 0);
    checkEqual(next, static_cast<double>(at.size()));
    check(now >= 1.6 * 16e6);
    const auto d13 = simulation.access([](core::Device& mcu) { return static_cast<std::uint16_t>(mcu.pin("D13") - mcu.pins().data()); });
    std::vector<double> rises, falls;
    for (std::size_t i = 0; i < at.size(); ++i)
        if (channel[i] == d13 && at[i] > 0)
            (state[i] == 1 ? rises : falls).push_back(at[i]);
    requireEqual(rises.size(), 2);
    requireEqual(falls.size(), 2);
    check(falls[0] - rises[0] == approx(8e6).epsilon(0.001));  // Half a second, in cycles
    check(rises[1] - rises[0] == approx(16e6).epsilon(0.001));
    for (std::size_t i = 0; i < at.size(); ++i)
        if (channel[i] == d13)
            checkEqual(volts[i], (state[i] == 1 ? 5.0f : 0.0f));

    webfront::bdd::section("a reader that is up to date gets nothing, and a stale epoch starts again", [&] {
        check(std::get<4>(web.signals(epoch, next)).empty());
        checkEqual(std::get<4>(web.signals(epoch - 1, next)).size(), at.size());
    });
    webfront::bdd::section("a reset restarts the capture", [&] {
        web.reset();
        const auto restarted = web.signals(epoch, next);
        checkEqual(std::get<0>(restarted), epoch + 1);
        checkEqual(std::get<3>(restarted), 0);
        checkEqual(std::get<4>(restarted).size(), simulation.access([](core::Device& mcu) { return mcu.pins().size(); }));  // One starting point per pin
    });
}};

const Scenario theSpiDisplayExampleLoadsThe{"The SPI display example loads the ILI9341 module and paints its window", {"app", "bridge", "tft"}, [] {
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp web;
    app::WebBridge bridge{web, simulation, ""};
    web.loadExample("tft_spi");
    simulation.pause();
    checkEqual(nlohmann::json::parse(web.circuit()).at("id"), "tft-spi-demo");
    simulation.access([](core::Device& mcu) { mcu.run(mcu.cyclesFor(std::chrono::milliseconds{1500}) - mcu.cycles()); });
    check(simulation.access([](core::Device& mcu) { return mcu.pin("D12")->level(); }));  // The firmware raises D12 once the window is painted
}};

namespace {

/// A working directory of its own, removed with it.
struct Workspace {
    Workspace() : path{std::filesystem::temp_directory_path() / std::format("siliconforge-saas-{:x}", std::random_device{}())} {
        std::filesystem::create_directories(path);
    }
    ~Workspace() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    Workspace(const Workspace&)            = delete;
    Workspace& operator=(const Workspace&) = delete;
    std::filesystem::path path;
};

bool registered(const TestApp& web, std::string_view name) {
    return std::ranges::find(web.registered, name) != web.registered.end();
}

}  // namespace

const Scenario aSessionOfTheServiceRegistersNoTerminal{"A session of the service registers neither the terminal nor the agent, and says so", {"app", "bridge", "saas"}, [] {
    given("a bridge with the capabilities of --saas", [&] {
        Workspace       directory;
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
        then("no sf.terminal.* function and no sf.agent.drive is registered, so the page gets \"unknown function\"", [&] {
            check(std::ranges::none_of(web.registered, [](const std::string& name) { return name.starts_with("sf.terminal."); }));
            check(!registered(web, "sf.agent.drive"));
            check(!bridge.agentUrl());
            check(!registered(web, "sf.toolchain"));  // Nor a function that would run a command of the machine (#346)
            check(!nlohmann::json::parse(web.call("sf.project")).contains("root"));  // Nor the place of the session on the server
            check(!registered(web, "sf.build"));
        });
        then("the emulation, the editor and the bench are still there", [&] {
            for (const auto* name : {"sf.run", "sf.loadFirmware", "sf.loadCircuit", "sf.files.read", "sf.files.write", "sf.bench.run", "sf.agent.state"})
                check(registered(web, name));
        });
        then("sf.mode() names the mode and its limits", [&] {
            const auto mode = nlohmann::json::parse(web.mode());
            checkEqual(mode.at("mode"), "saas");
            checkEqual(mode.at("terminal"), false);
            checkEqual(mode.at("agent"), false);
            checkEqual(mode.at("build"), false);
            checkEqual(mode.at("maxSpeed"), 1.0);
            checkEqual(mode.at("jsonLimit"), 256 * 1024);
            checkEqual(mode.at("firmwareLimit"), 1024 * 1024);
        });
    });
    given("a bridge of the workstation", [&] {
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, ""};
        then("sf.mode() names it, with every capability and no limit", [&] {
            const auto mode = nlohmann::json::parse(web.mode());
            checkEqual(mode.at("mode"), "workstation");
            checkEqual(mode.at("terminal"), true);
            checkEqual(mode.at("build"), true);
            check(registered(web, "sf.toolchain"));
            // What it finds depends on the machine: the answer has its shape, with Yosys first and needed.
            const auto chain = nlohmann::json::parse(web.call("sf.toolchain"));
            check(chain.at("ready").is_boolean());
            checkEqual(chain.at("tools")[0].at("name"), "yosys");
            checkEqual(chain.at("tools")[0].at("needed"), true);
            check(mode.at("maxSpeed").is_null());
            check(mode.at("firmwareLimit").is_null());
        });
        then("as fast as possible is still accepted", [&] {
            web.setSpeed(0);
            checkEqual(simulation.speedFactor(), 0.0);
        });
    });
}};

const Scenario aSessionOfTheServiceBoundsItsCircuit{"A session of the service keeps its edited circuit within what it can read back", {"app", "bridge", "saas"}, [] {
    given("a bridge with the capabilities of --saas and an empty breadboard", [&] {
        Workspace       directory;
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
        // A wire whose colour alone is 140 KiB: it fits in one operation, two of them make a circuit beyond the limit.
        const auto wire = [](std::string_view from, std::string_view to) {
            return nlohmann::json{{"op", "addWire"}, {"from", from}, {"to", to}, {"color", std::string(140 * 1024, 'x')}}.dump();
        };
        web.circuitEdit(wire("a1", "a5"));
        const auto before = web.circuit();
        when("an edit would take the circuit beyond 256 KiB", [&] {
            const auto error = rejection([&] { web.circuitEdit(wire("a2", "a6")); });
            then("it is refused with the limit in the message, and the circuit stays", [&] {
                checkEqual(error.code(), "siliconforge.overLimit");
                check(std::string_view{error.what()}.contains("more than the 256 KiB"));
                checkEqual(nlohmann::json::parse(web.circuit()).at("description"), nlohmann::json::parse(before).at("description"));
            });
        });
    });
}};

const Scenario aSessionOfTheServiceRefusesWhatGoesBeyond{"A session of the service refuses what goes beyond its limits with a message that names them", {"app", "bridge", "saas"}, [] {
    given("a bridge with the capabilities of --saas, started as fast as possible", [&] {
        Workspace       directory;
        app::Simulation simulation{mcu::create("atmega328p")};
        simulation.setSpeed(0);
        TestApp        web;
        app::WebBridge bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
        then("the session starts in real time", [&] { checkEqual(simulation.speedFactor(), 1.0); });
        when("the page asks for more speed than real time", [&] {
            const auto refused = rejection([&] { web.setSpeed(0); });
            const auto faster  = rejection([&] { web.setSpeed(2); });
            then("it is refused, and the speed stays", [&] {
                checkEqual(refused.code(), "siliconforge.overLimit");
                check(std::string_view{refused.what()}.contains("at most at x1 real time"));
                checkEqual(faster.code(), "siliconforge.overLimit");
                checkEqual(simulation.speedFactor(), 1.0);
            });
            then("a slower speed is accepted", [&] {
                web.setSpeed(0.5);
                checkEqual(simulation.speedFactor(), 0.5);
            });
        });
        when("the page uploads a firmware larger than 1 MiB", [&] {
            const auto error = rejection([&] { web.loadFirmware("big.hex", std::vector<std::uint8_t>(1024 * 1024 + 1, ':')); });
            then("it is refused before it is parsed, with the limit in the message", [&] {
                checkEqual(error.code(), "siliconforge.overLimit");
                checkEqual(std::string{error.what()}, "The firmware is 1048577 bytes, more than the 1 MiB this session accepts");
            });
        });
        when("the page uploads a circuit or an MCU description larger than 256 KiB", [&] {
            const std::string big(256 * 1024 + 1, ' ');
            const auto circuit = rejection([&] { web.loadCircuit("big", big); });
            const auto mcu     = rejection([&] { web.loadMcu(big); });
            then("both are refused with the limit in the message", [&] {
                checkEqual(circuit.code(), "siliconforge.overLimit");
                check(std::string_view{circuit.what()}.contains("256 KiB"));
                checkEqual(mcu.code(), "siliconforge.overLimit");
            });
        });
    });
}};

const Scenario theEditorOfASessionStaysInItsDirectory{"The editor of a session stays in its working directory", {"app", "bridge", "saas"}, [] {
    given("a session whose directory holds a source, beside a file outside it", [&] {
        Workspace outside;
        Workspace directory;
        std::ofstream{directory.path / "main.c", std::ios::binary} << "int main() {}\n";
        std::ofstream{outside.path / "secret.txt"} << "secret\n";
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
        then("its sources are read from the directory of the session, not from the current directory", [&] {
            checkEqual(nlohmann::json::parse(web.filesRead("main.c")).at("content"), "int main() {}\n");
            const auto listed = nlohmann::json::parse(web.filesList());
            checkEqual(listed.at("files").size(), 1);
        });
        then("an absolute path, .. and a link that leaves it are refused", [&] {
            const auto absolute = rejection([&] { (void)web.filesRead((outside.path / "secret.txt").generic_string()); });
            checkEqual(absolute.code(), "siliconforge.unknownFile");
            const auto above = rejection([&] { (void)web.filesRead("../" + outside.path.filename().generic_string() + "/secret.txt"); });
            checkEqual(above.code(), "siliconforge.unknownFile");
            std::error_code error;
            std::filesystem::create_symlink(outside.path / "secret.txt", directory.path / "link.txt", error);
            if (!error) {
                const auto linked = rejection([&] { (void)web.filesRead("link.txt"); });
                checkEqual(linked.code(), "siliconforge.unknownFile");
            }
        });
    });
}};

// One path through the life of a session: each step builds on the previous one, so the checks follow each other
// instead of being sections, which would each start the scenario again.
const Scenario aSessionOfTheServiceSavesItsState{"A session of the service saves its state, and a new emulation starts again from it",
                                                 {"app", "bridge", "saas", "persistence"}, [] {
    Workspace directory;
    {
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
        std::ofstream{directory.path / "firmware.hex", std::ios::binary} << "a file of the project\n";
        bridge.persist(directory.path, "2026-11-29T10:00:00Z");
        // The state is not a file of the project: the editor neither lists nor reads it, and a file of the project with
        // the name of a file of the state is left alone.
        {
            const auto listed = nlohmann::json::parse(web.filesList()).at("files");
            check(std::ranges::none_of(listed, [](const nlohmann::json& file) {
                const auto path = file.at("path").get<std::string>();
                return path == "session.json" || path.starts_with(".session");
            }));
            check(std::ranges::any_of(listed, [](const nlohmann::json& file) { return file.at("path") == "firmware.hex"; }));
            checkEqual(rejection([&] { (void)web.filesRead("session.json"); }).code(), "siliconforge.unknownFile");
            checkEqual(rejection([&] { (void)web.filesRead(".SESSION/firmware.hex"); }).code(), "siliconforge.unknownFile");
        }
        // It is saved at once, as a session with no firmware.
        {
            const auto saved = app::session::read(directory.path);
            check(saved.saved);
            checkEqual(saved.created, "2026-11-29T10:00:00Z");
            check(saved.warnings.empty());
            require(saved.state.firmware.has_value());
            check(saved.state.firmware->bytes.empty());
        }
        // The page loads an example, moves a component, turns another, slows it down and hands its settings.
        web.loadExample("demo");
        web.moveComponent("r-d13", R"({"b": "h21"})");
        web.setComponent("pot-a0", "position", 0.25);
        web.setSpeed(0.5);
        web.sessionSave(R"({"instruments": {"mode": "scope"}})");
        // The changes are written within a second.
        {
            std::optional<app::session::Restored> saved;
            for (int wait = 0; wait < 40; ++wait) {
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
                saved = app::session::read(directory.path);
                if (saved->state.speed == 0.5 && saved->state.page.is_object())
                    break;
            }
            checkEqual(saved->state.speed.value_or(0), 0.5);
            checkEqual(saved->state.firmware->name, "demo.hex");
            check(std::filesystem::is_regular_file(directory.path / ".session" / "firmware.hex"));
            checkEqual(saved->state.circuit->name, "arduino-demo");
            checkEqual(saved->state.page.at("instruments").at("mode"), "scope");
        }
        // Settings larger than 64 KiB, or that are not JSON, are refused.
        checkEqual(rejection([&] { web.sessionSave(std::string(app::session::pageLimit + 1, ' ')); }).code(), "siliconforge.overLimit");
        checkEqual(rejection([&] { web.sessionSave("{"); }).code(), "siliconforge.invalidValue");
    }
    // The end of the emulation saves its last state, run state included; the file of the project is as it was.
    {
        std::ifstream stream{directory.path / "firmware.hex", std::ios::binary};
        checkEqual(std::string{std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}}, "a file of the project\n");
    }
    auto saved = app::session::read(directory.path);
    check(saved.warnings.empty());
    checkEqual(saved.state.mcu->catalog.value_or(""), "atmega328p");
    checkEqual(saved.state.speed.value_or(0), 0.5);
    checkEqual(saved.state.running.value_or(false), true);
    checkEqual(saved.state.components.at("pot-a0").at("position").get<double>(), 0.25);
    const auto& components = saved.state.circuit->description.at("components");
    const auto  resistor   = std::ranges::find_if(components, [](const nlohmann::json& c) { return c.at("id") == "r-d13"; });
    require(resistor != components.end());
    checkEqual(resistor->at("at").at("b"), "h21");
    checkEqual(saved.state.page.at("instruments").at("mode"), "scope");

    // A new emulation given that state finds the components and the settings of the page.
    auto        device = mcu::create("atmega328p");
    const auto& hex    = saved.state.firmware->bytes;
    device->load(parseIntelHex(std::string_view{reinterpret_cast<const char*>(hex.data()), hex.size()}).value());
    app::Simulation simulation{std::move(device)};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, saved.state.firmware->name, "atmega328p", saved.state.circuit->description,
                          saved.state.circuit->name, directory.path, app::Capabilities::saas()};
    bridge.restore(saved.state.components, saved.state.page, {"one warning"}, "disk");
    checkEqual(bridge.savedState().components.at("pot-a0").at("position").get<double>(), 0.25);
    const auto first = nlohmann::json::parse(web.sessionRestore());
    checkEqual(first.at("origin"), "disk");
    checkEqual(first.at("page").at("instruments").at("mode"), "scope");
    checkEqual(first.at("warnings").size(), 1);
    checkEqual(nlohmann::json::parse(web.sessionRestore()).at("origin"), "memory");  // The next page finds it running.

    // A setting of a component that is gone is said, not fatal.
    bridge.restore(nlohmann::json{{"no-such-part", {{"position", 1.0}}}}, nullptr, {}, "disk");
    const auto said = nlohmann::json::parse(web.sessionRestore());
    requireEqual(said.at("warnings").size(), 1);
    check(said.at("warnings").at(0).get<std::string>().contains("no-such-part.position"));
}};

const Scenario aSessionOpenedAgainKeepsUnsavedChanges{"A session opened again keeps the unsaved changes of its circuit as a draft", {"app", "bridge", "saas"}, [] {
    given("a session whose circuit was edited and never saved, then opened again from its directory", [&] {
        Workspace directory;
        {
            app::Simulation simulation{mcu::create("atmega328p")};
            TestApp         web;
            app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path, app::Capabilities::saas()};
            web.circuitEdit(R"({"op": "addWire", "from": "a1", "to": "a5"})");
            bridge.persist(directory.path, "2026-12-09T10:00:00Z");
        }
        const auto saved = app::session::read(directory.path);
        require(saved.state.circuit.has_value());
        then("its state says where the circuit comes from, and that it has unsaved changes", [&] {
            checkEqual(saved.state.circuit->origin, "loaded");
            check(saved.state.circuit->unsaved);
        });
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", saved.state.circuit->description, saved.state.circuit->name,
                              directory.path, app::Capabilities::saas()};
        bridge.restoreDocument(*saved.state.circuit);
        when("the person chooses another circuit", [&] {
            web.selectCircuit("arduino-demo");
            then("the one left is kept as a draft", [&] {
                const auto drafts = directory.path / ".session" / "drafts";
                require(std::filesystem::is_directory(drafts));
                checkEqual(std::distance(std::filesystem::directory_iterator{drafts}, std::filesystem::directory_iterator{}), 1);
            });
        });
    });
}};

// Starting from nothing, saving, drafts (#126) ------------------------------------------------------------------------

namespace {
/// The state of the next frames pushed to a page.
nlohmann::json nextState(Frames& frames) {
    const auto count = frames.waitFor(0).size();
    return nlohmann::json::parse(frames.waitFor(count + 2).back());
}

std::string fileText(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}
}  // namespace

const Scenario aNewCircuitIsStartedSavedAndOpenedAgain{"A new circuit is started from a starter, saved in the project, saved again without a change and opened again",
                                                       {"app", "bridge", "circuit", "file"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path};
    auto            frames = std::make_shared<Frames>();
    web.started(TestUI{frames});
    given("a new circuit of 30 columns", [&] {
        web.call("sf.circuit.create", {R"({"columns": 30, "name": "Night light"})"});
        const auto made = nlohmann::json::parse(web.circuit());
        checkEqual(made.at("name"), "Night light");
        checkEqual(made.at("components").size(), 0U);
        auto state = nextState(*frames);
        checkEqual(state.at("circuitOrigin"), "new");
        checkEqual(state.at("circuitModified"), false);
        checkEqual(state.at("canUndo"), false);
        when("the Blink starter is built", [&] {
            const auto starters = nlohmann::json::parse(web.call("sf.circuit.starters"));
            requireEqual(starters.size(), 3U);
            checkEqual(starters[0].at("id"), "blink");
            checkEqual(starters[0].at("example"), "blink");
            checkEqual(starters[2].at("example"), nullptr);
            const auto started = nlohmann::json::parse(web.call("sf.circuit.start", {"blink"}));
            checkEqual(started.at("created"), nlohmann::json{"r-d13", "led-d13", "wire-1"});
            then("its firmware runs, the circuit has unsaved changes, and one undo takes the whole starter back", [&] {
                state = nextState(*frames);
                checkEqual(state.at("firmware"), "blink.hex");
                checkEqual(state.at("running"), true);
                checkEqual(state.at("circuitModified"), true);
                checkEqual(nlohmann::json::parse(web.call("sf.circuit.starters")).size(), 0U);  // Not on a circuit with parts
                (void)web.circuitUndo();
                checkEqual(nlohmann::json::parse(web.circuit()).at("components").size(), 0U);
                checkEqual(nextState(*frames).at("circuitModified"), false);
                (void)web.circuitRedo();
            });
        });
        when("it is built from the Blink starter and saved as a new file of the project", [&] {
            (void)web.call("sf.circuit.start", {"blink"});
            const auto saved = nlohmann::json::parse(web.call("sf.circuit.save", {"circuits/night-light.json", ""}));
            const auto file  = directory.path / "circuits" / "night-light.json";
            const auto text  = fileText(file);
            then("the file holds the circuit as circuit::format writes it, and the circuit has no unsaved change", [&] {
                checkEqual(text, web.call("sf.circuit.text"));
                checkEqual(*circuit::loadDescription(file), *circuit::parseDescription(web.call("sf.circuit.text")));
                state = nextState(*frames);
                checkEqual(state.at("circuitModified"), false);
                checkEqual(state.at("circuitFile"), "circuits/night-light.json");
                checkEqual(state.at("circuitOrigin"), "file");
            });
            then("saving it again changes no byte, and keeps its version", [&] {
                const auto again = nlohmann::json::parse(web.call("sf.circuit.save", {"circuits/night-light.json", saved.at("version").get<std::string>()}));
                checkEqual(again.at("version"), saved.at("version"));
                checkEqual(fileText(file), text);
            });
            then("a new file never replaces one that is there", [&] {
                checkEqual(rejection([&] { web.call("sf.circuit.save", {"circuits/night-light.json", ""}); }).code(), "siliconforge.fileChanged");
            });
            then("a file changed on the disk since it was read is not replaced", [&] {
                std::ofstream{file, std::ios::binary} << text << "\n";
                checkEqual(rejection([&] { web.call("sf.circuit.save", {"circuits/night-light.json", saved.at("version").get<std::string>()}); }).code(),
                           "siliconforge.fileChanged");
                checkEqual(fileText(file), text + "\n");
            });
            then("it is in the list of the circuits of the project, and opens again", [&] {
                const auto list = nlohmann::json::parse(web.call("sf.circuit.list"));
                checkEqual(list.at("project"), nlohmann::json::parse(R"([{"path": "circuits/night-light.json", "name": "Night light"}])"));
                check(std::ranges::count(list.at("builtin"), nlohmann::json("arduino-demo")) == 1);
                web.call("sf.circuit.open", {"circuits/night-light.json"});
                checkEqual(nlohmann::json::parse(web.circuit()).at("components").size(), 2U);
                checkEqual(nextState(*frames).at("circuitFile"), "circuits/night-light.json");
            });
        });
    });
}};

const Scenario aCircuitReplacedWithUnsavedChangesIsKeptAsADraft{"A circuit replaced with unsaved changes is kept as a draft, and restored exactly",
                                                                {"app", "bridge", "circuit", "file"}, [] {
    Workspace directory;
    given("the demonstration circuit, embedded in the binary, edited", [&] {
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path};
        auto            frames = std::make_shared<Frames>();
        web.started(TestUI{frames});
        checkEqual(nextState(*frames).at("circuitOrigin"), "builtin");
        (void)web.circuitEdit(R"({"op":"setProperty","id":"r-d13","name":"resistance","value":330})");
        const auto edited = nlohmann::json::parse(web.circuit());
        then("it becomes a copy, \"Arduino demo (edited)\", which an undo makes the embedded circuit again", [&] {
            checkEqual(edited.at("name"), "Arduino demo (edited)");
            checkEqual(nextState(*frames).at("circuitModified"), true);
            (void)web.circuitUndo();
            checkEqual(nlohmann::json::parse(web.circuit()).at("name"), "Arduino demo");
            checkEqual(nextState(*frames).at("circuitModified"), false);
            (void)web.circuitRedo();
        });
        when("a new circuit replaces it", [&] {
            web.call("sf.circuit.create", {"{}"});
            const auto notice = nextState(*frames).at("draft");
            then("it is kept as a draft, which the page offers to restore and lists", [&] {
                checkEqual(notice.at("name"), "Arduino demo (edited)");
                checkEqual(notice.at("closed"), false);
                const auto drafts = nlohmann::json::parse(web.call("sf.circuit.list")).at("drafts");
                requireEqual(drafts.size(), 1U);
                checkEqual(drafts[0].at("id"), notice.at("id"));
                check(std::filesystem::exists(directory.path / ".siliconforge" / "drafts" / (notice.at("id").get<std::string>() + ".json")));
            });
            then("restoring it gives the circuit exactly, with its unsaved changes, and removes the draft", [&] {
                web.call("sf.circuit.restore", {notice.at("id").get<std::string>()});
                checkEqual(nlohmann::json::parse(web.circuit()).at("components"), edited.at("components"));
                checkEqual(nlohmann::json::parse(web.circuit()).at("name"), "Arduino demo (edited)");
                const auto state = nextState(*frames);
                checkEqual(state.at("circuitModified"), true);
                checkEqual(state.at("circuitOrigin"), "draft");
                // The empty circuit it replaced had no change: no draft of it.
                checkEqual(nlohmann::json::parse(web.call("sf.circuit.list")).at("drafts").size(), 0U);
                checkEqual(rejection([&] { web.call("sf.circuit.restore", {"../session"}); }).code(), "siliconforge.unknownCircuit");
            });
        });
    });
    then("closing the window keeps the unsaved changes as a draft, announced once when it opens again", [&] {
        {
            app::Simulation simulation{mcu::create("atmega328p")};
            TestApp         web;
            app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path};
            (void)web.circuitEdit(R"({"op":"setName","name":"Closed with changes"})");
        }
        for (const bool announced : {true, false}) {
            app::Simulation simulation{mcu::create("atmega328p")};
            TestApp         web;
            app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path};
            auto            frames = std::make_shared<Frames>();
            web.started(TestUI{frames});
            const auto notice = nextState(*frames).at("draft");
            if (announced) {
                checkEqual(notice.at("name"), "Closed with changes");
                checkEqual(notice.at("closed"), true);
            } else
                checkEqual(notice, nullptr);
        }
    });
}};

const Scenario theStartersAreThoseOfTheChip{"The starters offered are those whose pins the chip has", {"app", "bridge", "circuit", "file"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("attiny424")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "attiny424", nullptr, {}, directory.path};
    checkEqual(web.call("sf.circuit.starters"), "[]");
    checkEqual(rejection([&] { web.call("sf.circuit.start", {"blink"}); }).code(), "siliconforge.invalidEdit");
}};

const Scenario aSessionOfTheServiceSavesNoCircuitFile{"A session of the service writes no circuit file, exports its circuit and keeps its drafts with its state",
                                                      {"app", "bridge", "saas", "file"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path,
                          app::Capabilities::saas()};
    check(!registered(web, "sf.circuit.save"));
    check(!registered(web, "sf.circuit.open"));
    checkEqual(nlohmann::json::parse(web.call("sf.circuit.list")).at("project"), nlohmann::json::array());
    checkEqual(web.call("sf.circuit.text"), circuit::format(circuit::builtinDescription("arduino-demo")));
    (void)web.circuitEdit(R"({"op":"setName","name":"Mine"})");
    web.call("sf.circuit.create", {"{}"});
    const auto drafts = nlohmann::json::parse(web.call("sf.circuit.list")).at("drafts");
    requireEqual(drafts.size(), 1U);
    check(std::filesystem::exists(directory.path / ".session" / "drafts" / (drafts[0].at("id").get<std::string>() + ".json")));
}};

const Scenario aDraftThatCannotBeWrittenRefusesTheReplacement{"A circuit whose draft cannot be written is not replaced", {"app", "bridge", "circuit", "file"}, [] {
    Workspace directory;
    std::ofstream{directory.path / ".siliconforge"} << "not a folder";
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", directory.path};
    (void)web.circuitEdit(R"({"op":"setName","name":"Mine"})");
    checkEqual(rejection([&] { web.call("sf.circuit.create", {"{}"}); }).code(), "siliconforge.writeFailed");
    checkEqual(nlohmann::json::parse(web.circuit()).at("name"), "Mine");
}};

// The tools of the agent that build the circuit (#134): the circuit read, the catalog searched, a place found, an edit
// refused with the rank, the diagnostics returned with their correction, the history, and a scenario run on the result.
namespace {
using Json = nlohmann::json;

/// One call of a tool of the agent, without the MCP around it (ApplicationMcpTests.cpp): the tool run with what the
/// switch of the person lets it change, as the result of tools/call would hold it.
Json tool(app::WebBridge<TestApp>& bridge, std::string name, Json arguments = Json::object()) {
    const auto& tools = bridge.agentTools();
    const auto  found = std::ranges::find(tools, name, &app::mcp::Tool::name);
    require(found != tools.end());
    try {
        auto value = found->wait ? found->wait(arguments, [] { return false; }) : found->call(arguments);
        if (found->finish)
            value = found->finish(arguments, std::move(value), bridge.agentMayDrive());
        return {{"isError", false}, {"structuredContent", std::move(value)}};
    } catch (const std::exception& error) {
        return {{"isError", true}, {"content", Json::array({{{"type", "text"}, {"text", error.what()}}})}};
    }
}
/// What a tool returned, as data; fails with the message of a refusal.
Json data(const Json& result) {
    if (result.at("isError").get<bool>())
        fail(result.at("content")[0].at("text").get<std::string>());
    return result.at("structuredContent");
}
std::string refusalOf(const Json& result) {
    require(result.at("isError").get<bool>());
    return result.at("content")[0].at("text").get<std::string>();
}
}  // namespace

const Scenario anAgentBuildsACircuitWithTheToolsAlone{"An agent builds a circuit with the tools alone, and a blinking scenario passes on it", {"app", "bridge", "mcp"}, [] {
    const std::filesystem::path firmware = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(firmware))
        skip(firmware.string(), " is missing: build the firmware (see firmware/README.md)");
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};

    given("an empty circuit made by circuit_new", [&] {
        data(tool(bridge, "circuit_new", {{"name", "Blink by the agent"}, {"board", 30}}));
        const auto seen = data(tool(bridge, "circuit_get"));
        checkEqual(seen.at("name"), "Blink by the agent");
        check(seen.at("components").empty());
        std::string leg;  // The hole of the leg of D13, read from the net labels
        for (const auto& [hole, label] : seen.at("nets").items())
            if (label == "D13")
                leg = hole;
        require(!leg.empty());

        then("the catalog finds a LED by its name and a resistor by its French keyword, and lists its categories without a query", [&] {
            const auto led = data(tool(bridge, "catalog_search", {{"query", "led"}}));
            require(!led.at("types").empty());
            checkEqual(led.at("types")[0].at("type"), "led");
            check(led.at("types")[0].at("properties").contains("color"));
            check(led.at("types")[0].at("referencePlacement").contains("anode"));
            checkEqual(data(tool(bridge, "catalog_search", {{"query", "résistance"}, {"limit", 3}})).at("types")[0].at("type"), "resistor");
            check(!data(tool(bridge, "catalog_search")).at("categories").empty());
            check(tool(bridge, "circuit_find_place", {{"type", "no-such-type"}}).at("isError").get<bool>());
        });
        then("a place found near D13 is accepted by circuit_edit, and so is every place offered", [&] {
            const auto offered = data(tool(bridge, "circuit_find_place", {{"type", "led"}, {"near", "D13"}}));
            require(!offered.at("places").empty());
            for (const auto& place : offered.at("places")) {
                const auto edited = tool(bridge, "circuit_edit", {{"operations", Json::array({Json{{"op", "add"}, {"type", "led"}, {"at", place.at("at")}}})}});
                check(!edited.at("isError").get<bool>());
                data(tool(bridge, "circuit_undo"));
            }
        });
        then("a LED placed where circuit_find_place says, its resistor and two wires make the circuit, saved in the project, and the scenario of blinking passes on it", [&] {
            const auto column  = static_cast<int>(std::stoul(leg.substr(1)));
            const auto offered = data(tool(bridge, "circuit_find_place", {{"type", "led"}, {"near", "D13"}}));
            require(!offered.at("places").empty());
            const auto led     = offered.at("places")[0].at("at");
            const auto anode   = led.at("anode").get<std::string>(), cathode = led.at("cathode").get<std::string>();
            const bool top     = anode[0] >= 'f';
            const auto anodeAt = static_cast<int>(std::stoul(anode.substr(1)));
            // The resistor arrives on the strip of the anode, from a free strip four columns before it (after it at the edge).
            const auto from  = anodeAt > 4 && anodeAt - 4 != column ? anodeAt - 4 : anodeAt + 4;
            const auto hole  = [&](std::string_view upper, std::string_view lower, int at) { return std::format("{}{}", top ? upper : lower, at); };
            const auto legAt = std::format("{}{}", leg[0] == 'j' ? "i" : "b", column);  // Beside the leg of D13
            const auto edit  = data(tool(bridge, "circuit_edit", {{"operations", Json::array({
                Json{{"op", "add"}, {"type", "led"}, {"at", led}},
                Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", hole("h", "c", from)}, {"b", hole("h", "c", anodeAt)}}}, {"properties", {{"resistance", 220}}}},
                Json{{"op", "addWire"}, {"from", legAt}, {"to", hole("i", "b", from)}},
                Json{{"op", "addWire"}, {"from", hole("j", "a", static_cast<int>(std::stoul(cathode.substr(1))))},
                     {"to", std::format("{}{}", top ? "T-" : "B-", cathode.substr(1))}}})}}));
            checkEqual(edit.at("created").size(), 4U);
            checkEqual(edit.at("summary"), "Added led-1, resistor-1 and 2 wires");
            checkEqual(edit.at("touched"), edit.at("created"));
            check(std::ranges::none_of(edit.at("diagnostics"), [](const Json& issue) { return issue.at("severity") != "info"; }));
            data(tool(bridge, "circuit_save", {{"path", "circuits/agent.json"}}));
            std::filesystem::create_directories(directory.path / "firmware");
            std::filesystem::create_directories(directory.path / "scenarios");
            std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex", std::filesystem::copy_options::overwrite_existing);
            std::ofstream{directory.path / "scenarios" / "agent-blink.json"} << R"({
  "formatVersion": 1, "name": "The LED of D13 blinks", "circuit": "../circuits/agent.json", "firmware": "../firmware/blink.hex",
  "steps": [
    {"label": "D13 goes high", "waitFor": {"pin": "D13", "state": "high"}, "timeout": "2s"},
    {"label": "D13 goes low", "waitFor": {"pin": "D13", "state": "low"}, "timeout": "2s"}
  ]
})";
            const auto run = data(tool(bridge, "bench_run", {{"scenario", "agent-blink.json"}}));
            checkEqual(run.at("verdict"), "pass");
        });
    });
}};

const Scenario anAgentSetsAKeyByItsCharacter{"set_component holds a key of a keypad by its character, and a hand-set state survives another edit and its undo", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("keypad-lock"), "keypad-lock", directory.path};
    data(tool(bridge, "set_component", {{"component", "pad"}, {"state", "key"}, {"value", "#"}}));
    const auto before = data(tool(bridge, "status")).dump();
    check(refusalOf(tool(bridge, "set_component", {{"component", "pad"}, {"state", "key"}, {"value", "Z"}})).size() > 0);
    checkEqual(data(tool(bridge, "status")).at("components"), Json::parse(before).at("components"));
    data(tool(bridge, "circuit_edit", {{"operations", Json::array({Json{{"op", "setName"}, {"name", "Other"}}})}}));
    data(tool(bridge, "circuit_undo"));
    checkEqual(data(tool(bridge, "status")).at("components"), Json::parse(before).at("components"));
    data(tool(bridge, "set_component", {{"component", "pad"}, {"state", "key"}, {"value", ""}}));
    check(data(tool(bridge, "status")).at("components") != Json::parse(before).at("components"));
}};

const Scenario aRefusedEditNamesTheOperationAndChangesNothing{"An edit of four operations whose third is invalid changes nothing and names rank 3, the rule and the hole", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Refusals"}}));
    const auto before = data(tool(bridge, "circuit_get"));
    const auto result = tool(bridge, "circuit_edit", {{"operations", Json::array({
        Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h20"}, {"b", "h24"}}}},
        Json{{"op", "add"}, {"type", "led"}, {"at", {{"anode", "f25"}, {"cathode", "f26"}}}},
        Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h20"}, {"b", "h26"}}}},
        Json{{"op", "addWire"}, {"from", "j28"}, {"to", "T-28"}}})}});
    const auto text = refusalOf(result);
    check(text.contains("Operation 3"));
    check(text.contains("already used"));
    check(text.contains("h20"));
    check(text.contains("circuit_find_place"));
    check(text.contains(" of ") || text.contains("an end of"));  // Who holds the hole is named
    checkEqual(data(tool(bridge, "circuit_get")), before);  // Nothing was applied
}};

const Scenario theDiagnosticsComeBackWithTheirCorrection{"circuit_edit of a LED without a resistor returns the diagnostic and its correction, which removes it", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Bare LED"}}));
    const auto seen = data(tool(bridge, "circuit_get"));
    // The leg of D13 of this chip on this board: the net labels name it.
    std::string leg;
    for (const auto& [hole, label] : seen.at("nets").items())
        if (label == "D13")
            leg = hole;
    require(!leg.empty());
    const auto column = std::stoul(leg.substr(1));
    const bool top    = leg.substr(0, 1) == "j";
    const auto anode  = std::format("{}{}", top ? "f" : "e", column + 4), cathode = std::format("{}{}", top ? "f" : "e", column + 5);
    const auto wired  = [&](unsigned offset) { return std::format("{}{}", top ? "j" : "a", column + offset); };
    const auto edited = data(tool(bridge, "circuit_edit", {{"operations", Json::array({
        Json{{"op", "add"}, {"type", "led"}, {"at", {{"anode", anode}, {"cathode", cathode}}}},
        Json{{"op", "addWire"}, {"from", leg}, {"to", wired(4)}},
        Json{{"op", "addWire"}, {"from", wired(5)}, {"to", top ? std::format("T-{}", column + 5) : std::format("B-{}", column + 5)}}})}}));
    const auto& issues = edited.at("diagnostics");
    const auto  bare   = std::ranges::find_if(issues, [](const Json& issue) { return issue.at("rule") == "led-without-resistor"; });
    require(bare != issues.end());
    require(!bare->at("fix").is_null());
    // Applying the correction is one more edit, and the diagnostic is gone.
    const auto fixed = data(tool(bridge, "circuit_edit", {{"operations", Json::array({bare->at("fix").at("operation")})}}));
    check(std::ranges::none_of(fixed.at("diagnostics"), [](const Json& issue) { return issue.at("rule") == "led-without-resistor"; }));
    // Undo takes the correction back as one entry (the diagnostic is back); redo does it again (and it is gone).
    data(tool(bridge, "circuit_undo"));
    check(std::ranges::any_of(data(tool(bridge, "circuit_get")).at("components"), [](const Json& part) { return part.at("type") == "led"; }));
    data(tool(bridge, "circuit_redo"));
    check(std::ranges::any_of(data(tool(bridge, "circuit_get")).at("components"), [](const Json& part) { return part.at("type") == "resistor"; }));
    const auto asked = data(tool(bridge, "circuit_find_place", {{"type", "potentiometer"}, {"rotation", 90}}));
    check(!asked.at("places").empty());  // A turned place is offered, and it is the holes of the part once turned
    for (const auto& place : asked.at("places")) {
        check(!tool(bridge, "circuit_edit", {{"operations", Json::array({Json{{"op", "add"}, {"type", "potentiometer"}, {"at", place.at("at")}, {"rotation", 90}}})}}).at("isError").get<bool>());
        data(tool(bridge, "circuit_undo"));
    }
}};

const Scenario aPlaceIsFoundNearAPointOfTheBoard{"circuit_find_place finds a place near D13 on the Mega board, named as the pin or as the point", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega2560")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega2560", circuit::builtinDescription("atmega2560-demo"), "atmega2560-demo", directory.path};
    check(!tool(bridge, "circuit_find_place", {{"type", "led"}, {"near", "@LED-L"}}).is_null());  // A point with no place on the board
    for (const auto* where : {"D13", "@D13"}) {
        const auto note    = info(where);
        const auto offered = data(tool(bridge, "circuit_find_place", {{"type", "led"}, {"near", where}}));
        check(!offered.at("places").empty());
    }
}};

const Scenario everyPlaceOfferedOnACrowdedBoardIsAccepted{"On a board loaded to 80 %, every place circuit_find_place offers is accepted by circuit_edit", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Crowded"}, {"board", 30}}));
    // The 60 strips of the board: a wire to a rail on 48 of them. Free: columns 3 to 12 of the top half, long enough for a
    // resistor, and columns 20 and 21 of the bottom one. A hole the chip or the rail refuses leaves its strip as it is.
    std::size_t loaded = 0;
    for (unsigned column = 1; column <= 30; ++column)
        for (const bool top : {true, false}) {
            if (top ? column >= 3 && column <= 12 : column == 20 || column == 21)
                continue;
            const auto wire = Json{{"op", "addWire"}, {"from", std::format("{}{}", top ? "h" : "c", column)}, {"to", std::format("{}{}", top ? "T-" : "B-", column)}};
            if (!tool(bridge, "circuit_edit", {{"operations", Json::array({wire})}}).at("isError").get<bool>())
                ++loaded;
        }
    checkEqual(loaded, std::size_t{48});
    const auto catalog = circuit::Library::builtin().catalog();
    std::size_t offeredPlaces = 0;
    for (const auto& entry : catalog.at("types")) {
        const auto type = entry.at("type").get<std::string>();
        for (const int rotation : {0, 90}) {
            const auto found = tool(bridge, "circuit_find_place", {{"type", type}, {"near", "D13"}, {"rotation", rotation}});
            if (found.at("isError").get<bool>())
                continue;
            for (const auto& place : data(found).at("places")) {
                auto add = Json{{"op", "add"}, {"type", type}, {"at", place.at("at")}};
                if (rotation)
                    add["rotation"] = rotation;
                const auto edited = tool(bridge, "circuit_edit", {{"operations", Json::array({add})}});
                if (edited.at("isError").get<bool>())
                    fail(type + ": " + edited.at("content")[0].at("text").get<std::string>());
                data(tool(bridge, "circuit_undo"));
                ++offeredPlaces;
            }
        }
    }
    check(offeredPlaces > 20U);
    check(!data(tool(bridge, "circuit_find_place", {{"type", "led"}})).at("places").empty());
    check(!data(tool(bridge, "circuit_find_place", {{"type", "resistor"}})).at("places").empty());
}};

const Scenario theSummarySaysWhatAnEditDid{"circuit_edit says in words what it added, removed, moved and set, and which parts it touched", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Words"}}));
    const auto edit = [&](Json operations) { return data(tool(bridge, "circuit_edit", {{"operations", std::move(operations)}})); };
    edit(Json::array({Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h2"}, {"b", "h6"}}}}, Json{{"op", "addWire"}, {"from", "j2"}, {"to", "T-2"}},
                      Json{{"op", "addWire"}, {"from", "j6"}, {"to", "T-6"}}}));
    const auto set = edit(Json::array({Json{{"op", "setProperty"}, {"id", "resistor-1"}, {"name", "resistance"}, {"value", 470}},
                                       Json{{"op", "move"}, {"id", "resistor-1"}, {"holes", {{"b", "h7"}}}}}));
    checkEqual(set.at("summary"), "Moved resistor-1; set resistor-1");
    checkEqual(set.at("touched"), Json::array({"resistor-1"}));
    const auto status = data(tool(bridge, "status"));
    checkEqual(status.at("circuitRevision"), set.at("revision"));
    checkEqual(status.at("diagnostics"), set.at("diagnostics").size());
    // Clients that ignore the instructions of the server (Mistral Vibe) learn the steps from status (#223).
    const auto howTo = status.at("howTo").get<std::string>();
    check(howTo.find(status.at("mcu").get<std::string>()) != std::string::npos);
    check(howTo.find("load_firmware") != std::string::npos);
    const auto removed = edit(Json::array({Json{{"op", "remove"}, {"ids", Json::array({"wire-1", "wire-2"})}}}));
    checkEqual(removed.at("summary"), "Removed 2 wires");
    check(removed.at("touched").empty());
    const auto mixed = edit(Json::array({Json{{"op", "add"}, {"type", "led"}, {"at", {{"anode", "f10"}, {"cathode", "f11"}}}},
                                         Json{{"op", "rename"}, {"id", "resistor-1"}, {"to", "r-1"}},
                                         Json{{"op", "addWire"}, {"from", "j10"}, {"to", "T-10"}}, Json{{"op", "remove"}, {"ids", Json::array({"wire-1"})}},
                                         Json{{"op", "setName"}, {"name", "Renamed"}}}));
    checkEqual(mixed.at("summary"), "Added led-1; renamed r-1; renamed the circuit");  // A wire added then removed is not said
    checkEqual(mixed.at("touched"), Json::array({"led-1", "r-1"}));
    // Added, renamed, then removed under its new id in the same list: nothing is said of it, and nothing lights.
    const auto gone = edit(Json::array({Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h14"}, {"b", "h18"}}}},
                                        Json{{"op", "rename"}, {"id", "resistor-1"}, {"to", "r-2"}}, Json{{"op", "remove"}, {"ids", Json::array({"r-2"})}},
                                        Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h14"}, {"b", "h18"}}}}}));
    checkEqual(gone.at("summary"), "Added resistor-1");
    checkEqual(gone.at("touched"), Json::array({"resistor-1"}));
    // The id of a wire given to a part by the same list: each is said for what it was then.
    edit(Json::array({Json{{"op", "addWire"}, {"id", "wire-2"}, {"from", "j28"}, {"to", "T-28"}}}));
    const auto reused = edit(Json::array({Json{{"op", "remove"}, {"ids", Json::array({"wire-2"})}},
                                          Json{{"op", "add"}, {"id", "wire-2"}, {"type", "resistor"}, {"at", {{"a", "h20"}, {"b", "h24"}}}}}));
    checkEqual(reused.at("summary"), "Added wire-2; removed 1 wire");
    checkEqual(reused.at("touched"), Json::array({"wire-2"}));
    // A field an operation does not have refuses it before anything changes.
    const auto before = data(tool(bridge, "circuit_get"));
    check(refusalOf(tool(bridge, "circuit_edit", {{"operations", Json::array({Json{{"op", "setName"}, {"name", "x"}, {"id", 1}}})}})).size() > 0);
    checkEqual(data(tool(bridge, "circuit_get")), before);
}};

const Scenario theExampleOfTheDescriptionIsAccepted{"The example circuit_edit gives to a model is accepted as it is written, with a resistor, a LED and two wires", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    const auto& listed = bridge.agentTools();
    const auto  found  = std::ranges::find(listed, std::string_view{"circuit_edit"}, &app::mcp::Tool::name);
    require(found != listed.end());
    const auto text  = found->description;
    const auto from  = text.find("[{"), to = text.find("}]", from);
    require(from != std::string::npos);
    require(to != std::string::npos);
    const auto operations = Json::parse(text.substr(from, to + 2 - from));
    checkEqual(operations.size(), 4U);
    data(tool(bridge, "circuit_new", {{"name", "Example"}}));
    checkEqual(data(tool(bridge, "circuit_edit", {{"operations", operations}})).at("summary"), "Added resistor-1, led-1 and 2 wires");
}};

const Scenario circuitSaveStaysInTheProject{"circuit_save stays in the project, and replaces the file it saved", {"app", "bridge", "mcp"}, [] {
    Workspace       directory;
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Saved"}}));
    checkEqual(data(tool(bridge, "circuit_save", {{"path", "circuits/mine.json"}})).at("path"), "circuits/mine.json");
    check(std::filesystem::exists(directory.path / "circuits" / "mine.json"));
    check(refusalOf(tool(bridge, "circuit_save", {{"path", "../outside.json"}})).size() > 0);
    check(!std::filesystem::exists(directory.path.parent_path() / "outside.json"));
    // Saved again, the file is replaced.
    checkEqual(data(tool(bridge, "circuit_save", {{"path", "circuits/mine.json"}})).at("path"), "circuits/mine.json");
}};

// The recipes of #240: what the two ways of loading a firmware and the optional load of bench_run do today, so that the
// migration of the MCP server keeps it.
const Scenario theAgentWorksOnAnFpgaWithItsOwnTools{"The agent is told how a design is made for an FPGA, loads one, and builds the project with the commands the person agreed to", {"app", "bridge", "mcp", "build"}, [] {
    const auto directory = std::filesystem::temp_directory_path() / "siliconforge-bridge-agent-fpga";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory / "prebuilt");
    const auto source = [](const char* relative) {
        std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    { std::ofstream{directory / "prebuilt" / "blink.json", std::ios::binary} << source("designs/blink/blink.json"); }
    { std::ofstream{directory / "tang-nano-4k.cst", std::ios::binary} << source("designs/blink/tang-nano-4k.cst"); }
#if defined(_WIN32)
    const std::vector<std::string> commands{"for /l %i in (1,1,400) do @echo 0123456789abcdef", "echo rtl/blink.v:4: Warning: something to see",
                                            "copy /y prebuilt\\blink.json build\\top.json"};
#else
    const std::vector<std::string> commands{"i=0; while [ $i -lt 400 ]; do echo 0123456789abcdef; i=$((i+1)); done", "echo 'rtl/blink.v:4: Warning: something to see'",
                                            "cp prebuilt/blink.json build/top.json"};
#endif
    const auto manifest = [&](const std::vector<std::string>& run) {
        std::ofstream{directory / "siliconforge.json"} << Json{{"formatVersion", 1},  {"environment", "fpga"},      {"board", "tang-nano-4k"},
                                                               {"build", run},        {"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"}}
                                                              .dump();
    };
    manifest(commands);
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory};

    then("status says what the chip is, and its steps are those of a design for an FPGA", [&] {
        const auto micro = data(tool(bridge, "status"));
        checkEqual(micro.at("environment"), "mcu");
        check(micro.at("howTo").get<std::string>().contains("avr-gcc"));
        web.select("gw1nsr-4c");
        const auto status = data(tool(bridge, "status"));
        checkEqual(status.at("environment"), "fpga");
        const auto howTo = status.at("howTo").get<std::string>();
        check(howTo.contains("GW1NSR-4C"));
        check(howTo.contains("Verilog"));
        check(howTo.contains("load_design"));
        check(howTo.contains("build"));
        check(!howTo.contains("avr-gcc"));  // No C for a chip that has no processor
    });
    then("load_design loads a netlist of the project with its constraints, and says what does not fit", [&] {
        // A microcontroller takes no design.
        check(!refusalOf(tool(bridge, "load_design", {{"design", "prebuilt/blink.json"}, {"constraints", "tang-nano-4k.cst"}})).empty());
        web.select("gw1nsr-4c");
        const auto loaded = data(tool(bridge, "load_design", {{"design", "prebuilt/blink.json"}, {"constraints", "tang-nano-4k.cst"}, {"run", false}}));
        checkEqual(loaded.at("firmware"), "blink.json");
        checkEqual(loaded.at("running"), false);
        checkEqual(loaded.at("environment"), "fpga");
        checkEqual(data(tool(bridge, "load_design", {{"design", "prebuilt/blink.json"}, {"constraints", "tang-nano-4k.cst"}})).at("running"), true);
        // A file outside the project, one that is not there, constraints that are not: refused, and the design stays.
        check(!refusalOf(tool(bridge, "load_design", {{"design", "../blink.json"}, {"constraints", "tang-nano-4k.cst"}})).empty());
        check(!refusalOf(tool(bridge, "load_design", {{"design", "prebuilt/blink.json"}, {"constraints", "nothing.cst"}})).empty());
        check(!refusalOf(tool(bridge, "load_design", {{"design", "tang-nano-4k.cst"}, {"constraints", "tang-nano-4k.cst"}})).empty());
        check(!refusalOf(tool(bridge, "load_design", {{"design", "prebuilt/blink.json"}})).empty());
        checkEqual(data(tool(bridge, "status")).at("firmware"), "blink.json");
        checkEqual(data(tool(bridge, "status")).at("running"), true);  // What ran goes on running: a refusal changes nothing
    });
    then("build runs nothing the person has not agreed to in the window, and says which commands they are", [&] {
        web.select("gw1nsr-4c");
        const auto refused = refusalOf(tool(bridge, "build"));
        check(refused.contains("has not agreed"));
        check(refused.contains("something to see"));  // The commands, for the agent to tell the person
        check(!std::filesystem::exists(directory / "build"));
    });
    then("once the person agreed in the window, build runs the commands, loads the design and says what the tools said", [&] {
        web.select("gw1nsr-4c");
        // The person presses Build and agrees: the page gives the commands back.
        checkEqual(Json::parse(bridge.build(Json{{"approve", commands}}.dump())).at("status"), "built");
        const auto built = data(tool(bridge, "build"));
        checkEqual(built.at("status"), "built");
        check(built.at("loaded") == Json({{"design", "build/top.json"}, {"constraints", "tang-nano-4k.cst"}}));
        check(!built.contains("manifest"));
        require(built.at("steps").size() == commands.size());
        // The end of a long output is kept, and said to be cut.
        const auto& first = built.at("steps")[0];
        checkEqual(first.at("outputCut"), true);
        check(first.at("output").get<std::string>().size() <= 4000 && first.at("output").get<std::string>().size() > 3990);
        check(!built.at("steps")[1].contains("outputCut"));
        require(built.at("diagnostics").size() == 1);
        checkEqual(built.at("diagnostics")[0].at("path"), "rtl/blink.v");
        checkEqual(built.at("emulation").at("firmware"), "top.json");
        checkEqual(built.at("emulation").at("environment"), "fpga");
        checkEqual(built.at("emulation").at("running"), true);  // What it loaded runs: the agent is about to read its pins
        checkEqual(data(tool(bridge, "build", {{"run", false}})).at("emulation").at("running"), false);
        // Other commands are not those the person agreed to: refused again, until the person agrees to them.
        auto more = commands;
        more.push_back("echo one more");
        manifest(more);
        check(refusalOf(tool(bridge, "build")).contains("one more"));
        checkEqual(Json::parse(bridge.build(Json{{"approve", more}}.dump())).at("status"), "built");
        checkEqual(data(tool(bridge, "build")).at("steps").size(), more.size());
        // Only the latest agreement holds, as in the window: back to the first commands, the agent is refused again,
        // and its own calls never count as an agreement.
        manifest(commands);
        check(refusalOf(tool(bridge, "build")).contains("has not agreed"));
        check(refusalOf(tool(bridge, "build")).contains("has not agreed"));
    });
    then("the service has no tool that builds", [&] {
        app::Simulation other{mcu::create("atmega328p")};
        TestApp         page;
        app::WebBridge  service{page, other, "", "atmega328p", nullptr, {}, directory, app::Capabilities::saas()};
        const auto&     tools = service.agentTools();
        check(std::ranges::find(tools, std::string{"build"}, &app::mcp::Tool::name) == tools.end());
    });
}};

const Scenario aFirmwareLoadedByTheToolAndByThePageIsTheSame{"load_firmware and sf.loadFirmware load the same firmware alike", {"app", "bridge", "mcp"}, [] {
    const std::filesystem::path firmware = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(firmware))
        skip(firmware.string(), " is missing: build the firmware (see firmware/README.md)");
    Workspace directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex", std::filesystem::copy_options::overwrite_existing);
    std::ifstream                   input{firmware, std::ios::binary};
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>{input}, {}};

    // The same chip run for the same cycles shows the same pins, whichever way its firmware came in.
    const auto loaded = [&](const std::function<void(app::WebBridge<TestApp>&, TestApp&)>& load) {
        app::Simulation simulation{mcu::create("atmega328p")};
        TestApp         web;
        app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
        load(bridge, web);
        simulation.pause();
        data(tool(bridge, "reset"));
        simulation.access([](core::Device& mcu) { mcu.run(100000); });
        return std::pair{data(tool(bridge, "status")).at("firmware"), data(tool(bridge, "read_pins"))};
    };
    const auto byTool = loaded([](auto& bridge, auto&) { data(tool(bridge, "load_firmware", {{"path", "firmware/blink.hex"}, {"run", false}})); });
    const auto byPage = loaded([&](auto&, auto& web) { web.loadFirmware("blink.hex", bytes); });
    checkEqual(byTool.first, "blink.hex");
    checkEqual(byPage.first, byTool.first);
    checkEqual(byPage.second, byTool.second);
}};

const Scenario benchRunLoadsOnlyWhenThePersonLetsTheAgentDrive{"bench_run answers its verdict with the controls kept, and loads only when it may", {"app", "bridge", "mcp"}, [] {
    const std::filesystem::path firmware = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(firmware))
        skip(firmware.string(), " is missing: build the firmware (see firmware/README.md)");
    Workspace directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::create_directories(directory.path / "scenarios");
    std::filesystem::create_directories(directory.path / "circuits");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex", std::filesystem::copy_options::overwrite_existing);
    app::Simulation simulation{mcu::create("atmega328p")};
    TestApp         web;
    app::WebBridge  bridge{web, simulation, "", "atmega328p", nullptr, {}, directory.path};
    data(tool(bridge, "circuit_new", {{"name", "Bench"}}));
    data(tool(bridge, "circuit_save", {{"path", "circuits/bench.json"}}));
    std::ofstream{directory.path / "scenarios" / "blink.json"} << R"({
  "formatVersion": 1, "name": "D13 goes high", "circuit": "../circuits/bench.json", "firmware": "../firmware/blink.hex",
  "steps": [{"label": "D13 goes high", "waitFor": {"pin": "D13", "state": "high"}, "timeout": "2s"}]
})";
    data(tool(bridge, "circuit_new", {{"name", "Mine"}}));
    const auto shown = [&] { return std::pair{data(tool(bridge, "circuit_get")), data(tool(bridge, "status")).at("firmware")}; };
    const auto mine  = shown();
    const auto run   = [&](bool load) { return data(tool(bridge, "bench_run", {{"scenario", "blink.json"}, {"load", load}})); };

    given("a window that holds another circuit than the one of the scenario", [&] {
        then("without load, the verdict comes and the window is unchanged, whoever holds the controls", [&] {
            for (const bool drive : {true, false}) {
                bridge.letAgentDrive(drive);
                const auto result = run(false);
                checkEqual(result.at("verdict"), "pass");
                check(!result.contains("loaded"));
                check(!result.contains("notLoaded"));
                checkEqual(shown(), mine);
            }
        });
        then("with load and the controls kept, the verdict comes with the reason, and the window is unchanged", [&] {
            bridge.letAgentDrive(false);
            const auto result = run(true);
            checkEqual(result.at("verdict"), "pass");
            check(result.at("notLoaded").template get<std::string>().size() > 0);
            check(!result.contains("loaded"));
            checkEqual(shown(), mine);
        });
        then("with load and the agent driving, the circuit and the firmware of the scenario are in the window", [&] {
            bridge.letAgentDrive(true);
            const auto result = run(true);
            checkEqual(result.at("loaded").at("firmware"), "firmware/blink.hex");
            checkEqual(data(tool(bridge, "circuit_get")).at("name"), "Bench");
            checkEqual(data(tool(bridge, "status")).at("firmware"), "blink.hex");
        });
    });
}};
