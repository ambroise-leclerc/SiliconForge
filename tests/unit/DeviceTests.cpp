// core::Device and core::Processor (ADR 0014, #302): the circuit asks a chip for its package, its pins and its clock,
// whatever the chip is made of. A device without a processor, such as an FPGA will be, is plugged like a microcontroller.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/core/Device.hpp>
#include <siliconforge/mcu/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <nlohmann/json.hpp>
#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
/// A chip in the package of the ATmega328P that executes nothing: its pins are driven by the test.
class PlainDevice : public core::Device {
public:
    PlainDevice() : chip(mcu::create("atmega328p")->chipJson()) {
        const auto view = Json::parse(chip);
        pinList.reserve(view.at("pins").size());  // The circuit keeps their addresses
        // A supply pin has no port, and a pin without a name on the board has no label: both are null in the view.
        const auto text = [](const Json& pin, const char* key) { return pin.contains(key) && pin.at(key).is_string() ? pin.at(key).get<std::string>() : std::string{}; };
        for (const auto& pin : view.at("pins"))
            if (const auto port = text(pin, "port"); !port.empty())
                pinList.emplace_back(port, text(pin, "label"), &clock);
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "Plain"; }
    [[nodiscard]] std::string_view architecture() const noexcept override { return "none"; }
    [[nodiscard]] u64              clockHz() const noexcept override { return 1'000'000; }
    [[nodiscard]] std::string_view chipJson() const noexcept override { return chip; }
    void                           reset() override { scheduler.clear(); }
    RunResult                      run(Cycles budget) override {
        const Cycles start = clock, end = clock + budget;
        while (scheduler.nextEventAt() <= end) {
            clock = scheduler.nextEventAt();
            scheduler.runDue(clock);
            if (stop.exchange(false))
                return {StopReason::Requested, clock - start};
        }
        clock = end;
        return {stop.exchange(false) ? StopReason::Requested : StopReason::BudgetReached, budget};
    }
    void               requestStop() noexcept override { stop.store(true); }
    Scheduler::EventId schedule(Cycles at, Scheduler::Callback callback) override { return scheduler.schedule(at, std::move(callback)); }
    void               cancel(Scheduler::EventId id) override { scheduler.cancel(id); }
    [[nodiscard]] Cycles                cycles() const noexcept override { return clock; }
    [[nodiscard]] std::span<Pin>        pins() noexcept override { return pinList; }
    [[nodiscard]] std::span<SerialPort> serialPorts() noexcept override { return {}; }

private:
    std::string       chip;
    Cycles            clock{0};
    Scheduler         scheduler;
    std::vector<Pin>  pinList;
    std::atomic<bool> stop{false};
};
}  // namespace

const Scenario aDeviceWithoutAProcessorDrivesACircuit{"A device without a processor drives a circuit", {"core", "device", "circuit"}, [] {
    PlainDevice device;
    check(device.processor() == nullptr);
    check(device.serial() == nullptr);
    auto created = circuit::Circuit::create(circuit::builtinDescription("arduino-demo"));
    require(created);
    auto& model = **created;
    require(model.attach(device));
    check(model.shorts().empty());

    auto* d13 = device.pin("D13");
    require(d13 != nullptr);
    checkEqual(d13->name(), std::string{"PB5"});
    d13->configure(true, true, false);
    model.update();
    check(model.state("led-d13", "brightness").value_or(0.0) > 0.5);
    d13->configure(true, false, false);
    model.update();
    check(model.state("led-d13", "brightness").value_or(1.0) == approx(0.0).margin(1e-6));

    section("its inputs read the circuit", [&] {
        require(model.set("pot-a0", "position", 0.9));
        model.update();
        checkEqual(device.pin("A0")->state(), PinState::High);
        require(model.set("pot-a0", "position", 0.1));
        model.update();
        checkEqual(device.pin("A0")->state(), PinState::Low);
    });

    section("time advances by its clock, and a stop can be asked for", [&] {
        Cycles seen = 0;
        (void)device.schedule(500, [&](Cycles) { seen = device.cycles(); });
        const auto ran = device.run(1000);
        checkEqual(ran.reason, StopReason::BudgetReached);
        checkEqual(seen, Cycles{500});
        checkEqual(device.cycles(), Cycles{1000});
        device.requestStop();
        checkEqual(device.run(10).reason, StopReason::Requested);
    });
    model.detach();
}};

const Scenario aMicrocontrollerIsADeviceWithAProcessor{"A microcontroller is a device with a processor", {"core", "device"}, [] {
    auto        chip   = mcu::create("atmega328p");
    core::Device& device = *chip;
    require(device.processor() != nullptr);
    checkEqual(device.processor(), static_cast<core::Processor*>(chip.get()));
    checkEqual(device.processor()->programCounter(), Address{0});
    check(!device.processor()->registers().empty());
    const Mcu& constant = *chip;
    checkEqual(constant.processor(), static_cast<const core::Processor*>(chip.get()));
    checkEqual(std::as_const(device).processor(), constant.processor());

    section("a stop asked of the device is the one its debugger carries", [&] {
        device.requestStop();
        checkEqual(device.run(1000).reason, StopReason::Requested);
    });
}};

// Descriptions by family (ADR 0014, #303): the architecture a description names chooses who validates it and who builds
// its device.
const Scenario theArchitectureOfADescriptionChoosesItsFamily{"The architecture of a description chooses its family", {"core", "device", "description"}, [] {
    const auto has = [](std::string_view name) { return std::ranges::contains(mcu::families(), name); };
    check(has("avr"));

    section("an architecture no family has is refused where it is written", [&] {
        auto description            = mcu::builtinDescription("atmega328p");
        description["architecture"] = "riscv";
        const auto refused          = mcu::validate(description);
        require(!refused);
        checkEqual(refused.error().path, std::string{"/architecture"});
        check(refused.error().message.contains("riscv"));
        const auto loaded = mcu::loadJson(description.dump());
        require(!loaded);
        checkEqual(loaded.error().path, std::string{"/architecture"});
    });

    section("a second family validates and builds its own devices", [&] {
        const mcu::Family plain{"plain",
                                [](const Json& description) -> std::expected<void, mcu::LoadError> {
                                    if (!description.contains("name"))
                                        return std::unexpected(mcu::LoadError{"/name", "A plain device has a name"});
                                    return {};
                                },
                                [](Json) -> std::unique_ptr<core::Device> { return std::make_unique<PlainDevice>(); }};
        {
            // The name is copied: the family is still found once the text it was registered with is gone.
            std::string name{"plain"};
            auto        named         = plain;
            named.architecture        = name;
            check(mcu::addFamily(named) || has("plain"));  // Added once for the process, whichever scenario runs first
            name.assign("gone!");
        }
        check(!mcu::addFamily(plain));
        check(has("plain"));

        const auto refused = mcu::loadDevice(R"({"architecture": "plain"})");
        require(!refused);
        checkEqual(refused.error().path, std::string{"/name"});

        auto device = mcu::loadDevice(R"({"architecture": "plain", "name": "Plain"})");
        require(device);
        checkEqual((*device)->name(), std::string_view{"Plain"});
        check((*device)->processor() == nullptr);

        // What loads a microcontroller says that this is not one.
        const auto notAnMcu = mcu::loadJson(R"({"architecture": "plain", "name": "Plain"})");
        require(!notAnMcu);
        checkEqual(notAnMcu.error().path, std::string{"/architecture"});
    });

    section("an AVR description still loads as a microcontroller", [&] {
        auto chip = mcu::loadJson(mcu::builtinDescription("attiny424").dump());
        require(chip);
        checkEqual((*chip)->architecture(), std::string_view{"avr"});
    });
}};

const Scenario everyDescriptionOfMcusIsBuiltIn{"Every description of mcus/ is built in", {"core", "device", "description"}, [] {
    std::vector<std::string> files;
    for (const auto& entry : std::filesystem::directory_iterator{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "mcus"})
        if (entry.path().extension() == ".json")
            files.push_back(entry.path().stem().string());
    std::ranges::sort(files);
    const auto builtin = mcu::builtinNames();
    checkEqual(std::vector<std::string>(builtin.begin(), builtin.end()), files);
    for (const auto& name : files) {
        const auto note = info(name);
        check(mcu::validate(mcu::builtinDescription(name)));
        check(mcu::create(name) != nullptr);
    }
    checkEqual(mcu::available().front(), mcu::defaultName);
}};
