// An FPGA as a chip (ADR 0014, #326): a device without a processor, whose pins do what the design it is configured
// with says. The descriptions of fpgas/ come from the chip database of Project Apicula (tools/apicula2json).

#include <siliconforge/arch/fpga/Device.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <nlohmann/json.hpp>
#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
std::string sourceFile(const std::filesystem::path& relative) {
    std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

fpga::Design blink() {
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/blink.json"));
    require(design);
    return std::move(*design);
}

/// The blinker of tests/data/fpga on a Tang Nano 4K: its 27 MHz clock on the pin 45, its LED on the pin 10.
constexpr const char* tangNano4k = R"(// Tang Nano 4K
IO_LOC "clk" 45;
IO_PORT "clk" IO_TYPE=LVCMOS33 PULL_MODE=UP;
IO_LOC "button" 15;
IO_PORT "button" PULL_MODE=UP;
IO_LOC "led" 10;
IO_LOC "count[0]" 13;
IO_LOC "count[1]" 14;
IO_LOC "count[2]" 16;
)";

fpga::Constraints constraints(std::string_view text) {
    auto parsed = fpga::Constraints::parseCst(text);
    require(parsed);
    return std::move(*parsed);
}
}  // namespace

const Scenario theBuiltInFpgas{"The built-in FPGAs are described from the chip database of Apicula", {"fpga", "device"}, [] {
    const auto names = fpga::builtinNames();
    check(std::ranges::find(names, std::string_view{"gw1nsr-4c"}) != names.end());
    check(std::ranges::find(names, std::string_view{"gw1nr-9"}) != names.end());
    for (const auto name : names) {
        const auto note = info(std::string{name});
        const auto valid = fpga::validate(fpga::builtinDescription(name));
        const auto why   = info(valid ? std::string{} : valid.error().path + ": " + valid.error().message);
        check(valid.has_value());
    }
    check(fpga::create("no-such-chip") == nullptr);

    const auto nano4k = fpga::create("GW1NSR-4C");  // Whatever the case
    require(nano4k != nullptr);
    checkEqual(nano4k->name(), std::string_view{"GW1NSR-4C"});
    checkEqual(nano4k->architecture(), std::string_view{"fpga"});
    checkEqual(nano4k->clockHz(), u64{54'000'000});
    check(nano4k->supplyVoltage() == approx(3.3));
    check(nano4k->processor() == nullptr);  // Nothing to step, no registers
    check(nano4k->serialPorts().empty());
    checkEqual(nano4k->pins().size(), std::size_t{39});  // The user I/O of the QFN48
    const auto chip = Json::parse(nano4k->chipJson());
    checkEqual(chip.at("package").get<std::string>(), std::string{"QFN48P"});
    checkEqual(chip.at("pins").size(), std::size_t{48});
    // A pin is found by its name, as any device finds it.
    require(nano4k->pin("IOT7A") != nullptr);
    check(nano4k->pin("IOT7A")->state() == PinState::Floating);

    const auto nano9k = fpga::create("gw1nr-9");
    require(nano9k != nullptr);
    checkEqual(nano9k->pins().size(), std::size_t{71});
    checkEqual(Json::parse(nano9k->chipJson()).at("pins").size(), std::size_t{88});
}};

const Scenario anFpgaIsAFamily{"The family fpga builds a device, which is not a microcontroller", {"fpga", "device", "description"}, [] {
    check(std::ranges::contains(mcu::families(), std::string{"fpga"}));
    const auto text   = fpga::builtinDescription("gw1nsr-4c").dump();
    auto       device = mcu::loadDevice(text);
    require(device);
    checkEqual((*device)->architecture(), std::string_view{"fpga"});
    check((*device)->processor() == nullptr);
    const auto asMcu = mcu::loadJson(text);
    require(!asMcu);
    checkEqual(asMcu.error().path, std::string{"/architecture"});

    section("a description is checked by the schema of its family, and beyond", [&] {
        const auto refused = [&](auto change) {
            auto description = fpga::builtinDescription("gw1nsr-4c");
            change(description);
            const auto result = mcu::validate(description);
            require(!result);
            return result.error().path;
        };
        checkEqual(refused([](Json& d) { d["cpu"] = Json::object(); }), std::string{""});  // Not a property of an FPGA
        checkEqual(refused([](Json& d) { d.erase("clockHz"); }), std::string{"/clockHz"});
        checkEqual(refused([](Json& d) { d["package"]["pins"][1]["n"] = 1; }), std::string{"/package/pins/1/n"});
        checkEqual(refused([](Json& d) { d["package"]["pins"][1]["port"] = "IOT10A"; }), std::string{"/package/pins/1/port"});
        checkEqual(refused([](Json& d) { d["package"]["pins"][1]["port"] = "12"; }), std::string{"/package/pins/1/port"});
        checkEqual(refused([](Json& d) { d["package"]["pins"].erase(47); d["package"]["pins"][0]["n"] = 49; }), std::string{"/package/pins"});
        checkEqual(refused([](Json& d) { d["oscillators"] = Json::array({{{"pin", "5"}, {"hz", 27'000'000}}}); }), std::string{"/oscillators/0/pin"});  // A supply
        checkEqual(refused([](Json& d) { d["oscillators"] = Json::array({{{"pin", "45"}, {"hz", 10'000'000}}}); }), std::string{"/oscillators/0/hz"});
        checkEqual(refused([](Json& d) { d["inputThresholds"] = {{"low", 0.7}, {"high", 0.3}}; }), std::string{"/inputThresholds/low"});
    });

    section("the oscillators of a description are those of its reference board: the chip alone has no clock", [&] {
        const auto description = fpga::builtinDescription("gw1nsr-4c");
        // The crystal of a Tang Nano 4K, which a circuit made for this chip starts with.
        check(description.at("oscillators") == Json::array({{{"pin", "45"}, {"hz", 27'000'000}}}));
        check(fpga::builtinDescription("gw1nr-9").at("oscillators") == Json::array({{{"pin", "52"}, {"hz", 27'000'000}}}));
        fpga::Device chip{description};
        require(chip.configure(blink(), constraints(tangNano4k)));
        chip.pin("IOB5A")->setExternal(true);
        const auto count = *chip.design()->findPort("count");
        chip.run(40);
        checkEqual(chip.design()->value(count), u64{0});  // Nothing clocks it
        require(chip.setOscillator("45", 27'000'000));  // The board, or the circuit, says so
        chip.run(40);
        check(chip.design()->value(count) > 0);
        // Every oscillator removed, the clock input follows its pin again: pulled up, which is one last edge when the
        // oscillator was low, and none after.
        chip.clearOscillators();
        chip.run(1);
        const auto stopped = chip.design()->value(count);
        chip.run(40);
        checkEqual(chip.design()->value(count), stopped);
    });
}};

const Scenario aDesignBlinksAPin{"A design blinks a pin at the frequency its clock gives it", {"fpga", "device"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    require(chip->configure(blink(), constraints(tangNano4k)));
    require(chip->setOscillator("45", 27'000'000));
    check(chip->design() != nullptr);
    auto* led    = chip->pin("IOT7A");   // The pin 10
    auto* button = chip->pin("IOB5A");   // The pin 15
    require(led != nullptr && button != nullptr);
    check(led->isOutput());
    check(!button->isOutput());
    check(button->hasPullUp());  // PULL_MODE=UP: released, the button reads high
    check(button->level());

    std::vector<Cycles> changes;
    std::vector<bool>   levels;
    led->subscribe([&](const Pin& pin, Cycles at) {
        changes.push_back(at);
        levels.push_back(pin.level());
    });
    // The time base is 54 MHz: the clock rises at the cycles 1, 3, 5... The LED is the bit 3 of a 4-bit counter: it
    // comes on at the 8th rising edge and goes off at the 16th.
    const auto ran = chip->run(100);
    checkEqual(ran.reason, StopReason::BudgetReached);
    checkEqual(ran.elapsed, Cycles{100});
    checkEqual(chip->cycles(), Cycles{100});
    check(changes == std::vector<Cycles>{15, 31, 47, 63, 79, 95});
    check(levels == std::vector<bool>{true, false, true, false, true, false});
    check(chip->settled());
    // One second of the board: 27 000 000 edges, 1 687 500 periods of the LED.
    checkEqual(chip->cyclesFor(std::chrono::seconds{1}), Cycles{54'000'000});

    section("an input follows its pin, between two runs and during one", [&] {
        const auto count = *chip->design()->findPort("count");
        button->setExternal(false);  // Pressed: the counter is held at zero from the next edge
        chip->run(4);
        checkEqual(chip->design()->value(count), u64{0});
        chip->run(40);
        checkEqual(chip->design()->value(count), u64{0});
        check(!led->level());
        // Released at an exact instant, by an event of the circuit: the clock rises at 145, 147...
        checkEqual(chip->cycles(), Cycles{144});
        (void)chip->schedule(146, [&](Cycles) { button->setExternal(true); });
        chip->run(3);  // To 147: one edge counted
        checkEqual(chip->design()->value(count), u64{1});
    });

    section("the other outputs are driven too, and an unplaced one is not", [&] {
        // count[0] on the pin 13 toggles at each rising edge; count[3] has no constraint.
        auto* bit0 = chip->pin("IOB4A");
        require(bit0 != nullptr);
        check(bit0->isOutput());
        const auto before = bit0->level();
        chip->run(2);
        check(bit0->level() != before);
        check(!chip->pin("IOB6B")->isOutput());  // The pin 17: nothing placed there
    });

    section("a reset restarts the design, the clock and the time", [&] {
        chip->reset();
        checkEqual(chip->cycles(), Cycles{0});
        check(!led->level());
        changes.clear();
        chip->run(32);
        check(changes == std::vector<Cycles>{15, 31});
    });

    section("a stop can be asked for", [&] {
        chip->requestStop();
        checkEqual(chip->run(10).reason, StopReason::Requested);
        (void)chip->schedule(chip->cycles() + 5, [&](Cycles) { chip->requestStop(); });
        const auto stopped = chip->run(100);
        checkEqual(stopped.reason, StopReason::Requested);
        checkEqual(stopped.elapsed, Cycles{5});
    });

    section("without its design, every pin is an input again", [&] {
        chip->unconfigure();
        check(chip->design() == nullptr);
        check(!led->isOutput());
        check(!button->hasPullUp());
        checkEqual(chip->run(10).elapsed, Cycles{10});  // Time still advances
    });

    section("a clock that does not fit leaves the one the pin had", [&] {
        check(!chip->setOscillator("45", 10'000'000));
        changes.clear();
        chip->run(32);
        checkEqual(changes.size(), std::size_t{2});  // Still clocked at 27 MHz
    });

    section("without its oscillator, the clock input follows its pin again", [&] {
        const auto clk = *chip->design()->findPort("clk");
        chip->run(1);  // The oscillator is high
        check(chip->design()->level(clk, 0));
        require(chip->setOscillator("45", 0));
        chip->run(1);
        check(chip->design()->level(clk, 0) == chip->pin("IOT13A")->level());  // Pulled up: PULL_MODE=UP
        chip->pin("IOT13A")->setExternal(false);
        chip->run(1);
        check(!chip->design()->level(clk, 0));
    });

    section("the clock a pin already has goes on as it runs, and only the others are removed", [&] {
        chip->run(1);  // The oscillator is high: half a period in
        const auto clk = *chip->design()->findPort("clk");
        check(chip->design()->level(clk, 0));
        require(chip->setOscillator("45", 27'000'000));  // The same clock again
        check(chip->design()->level(clk, 0));            // Not started again from its low level
        changes.clear();
        chip->run(100);
        // The edges it would have had: the LED changed last at the cycle 95, and changes every 16 cycles.
        check(changes == std::vector<Cycles>{111, 127, 143, 159, 175, 191});
        require(chip->setOscillator("13", 13'500'000));  // Another one, on another pin
        const std::string kept[] = {"45"};
        chip->keepOscillators(kept);
        changes.clear();
        chip->run(64);
        checkEqual(changes.size(), std::size_t{4});  // Still clocked at 27 MHz
        chip->keepOscillators({});
        changes.clear();
        chip->run(64);
        check(changes.empty());
    });

    section("the oscillator can be removed, and must fit the time base", [&] {
        require(chip->setOscillator("45", 0));
        changes.clear();
        chip->run(100);
        check(changes.empty());
        check(!chip->setOscillator("45", 10'000'000));  // 2.7 cycles a half period
        check(!chip->setOscillator("99", 27'000'000));
        check(!chip->checkOscillator("45", 10'000'000));  // Asked without changing anything
        check(!chip->checkOscillator("99", 27'000'000));
        check(chip->checkOscillator("45", 13'500'000).has_value());
        check(!chip->setOscillator("45", u64{1} << 63));    // Twice this frequency would wrap
        check(!chip->setOscillator("45", 54'000'000));  // Faster than half the time base
        require(chip->setOscillator("IOT13A", 13'500'000));  // By the name of the pin: half the speed
        chip->run(100);
        require(changes.size() >= 2);
        checkEqual(changes[1] - changes[0], Cycles{32});  // Eight periods of four cycles
    });
}};

const Scenario theCounterDesignCountsOnSixPins{"The design of the counter example counts on six pins at the instants the reference simulator gives", {"fpga", "device", "example"}, [] {
    auto design = fpga::Design::parse(sourceFile("designs/counter/counter.json"));
    require(design);
    checkEqual(design->statistics().registers, std::size_t{29});  // The divider of 23 bits and the count of 6
    auto chip = fpga::create("gw1nr-9");
    require(chip != nullptr);
    require(chip->configure(std::move(*design), constraints(sourceFile("designs/counter/tang-nano-9k.cst"))));
    require(chip->setOscillator("52", 27'000'000));
    // The six LED pins of a Tang Nano 9K, from the bit 0, and its two keys.
    const std::vector<Pin*> leds{chip->pin("IOL15A"), chip->pin("IOL16B"), chip->pin("IOL21B"), chip->pin("IOL22B"), chip->pin("IOL25B"), chip->pin("IOL26B")};
    auto* reset = chip->pin("IOL5A");  // The pin 4, the key S1
    auto* hold  = chip->pin("IOT2A");  // The pin 3, the key S2
    require(reset != nullptr && hold != nullptr);
    check(reset->hasPullUp());
    check(hold->hasPullUp());
    // What the pins show: a LED of this board is lit by a low pin, so the count is driven inverted.
    const auto shown = [&] {
        unsigned value = 0;
        for (std::size_t bit = 0; bit < leds.size(); ++bit) {
            require(leds[bit] != nullptr);
            check(leds[bit]->isOutput());
            value |= static_cast<unsigned>(!leds[bit]->level()) << bit;
        }
        return value;
    };
    std::vector<Cycles> changes, second;
    leds[0]->subscribe([&](const Pin&, Cycles at) { changes.push_back(at); });
    leds[1]->subscribe([&](const Pin&, Cycles at) { second.push_back(at); });
    checkEqual(shown(), 0U);
    // Icarus Verilog 14.0 on designs/counter/counter.v, a clock that rises at the cycles 1, 3, 5...: the count is 1 at
    // the cycle 13 499 999 (the 6 750 000th edge); held from 13 500 002 for 1000 cycles, it is 2 at 27 000 999; the
    // reset taken at 27 001 002 puts it back to zero at 27 001 003.
    chip->run(13'500'002);
    checkEqual(shown(), 1U);
    hold->setExternal(false);
    chip->run(1000);
    hold->setExternal(true);
    chip->run(13'500'000);
    checkEqual(shown(), 2U);
    require(changes.size() == 2);
    checkEqual(changes[0], Cycles{13'499'999});
    checkEqual(changes[1], Cycles{27'000'999});
    reset->setExternal(false);
    chip->run(4);
    checkEqual(shown(), 0U);
    // The bit 1 came with the count of 2 and goes with the reset; the bit 0 did not move.
    check(second == std::vector<Cycles>{27'000'999, 27'001'003});
    checkEqual(changes.size(), std::size_t{2});
}};

const Scenario thePwmDesignWidensItsPulse{"The design of the PWM example widens its pulse at the instants the reference simulator gives", {"fpga", "device", "example"}, [] {
    auto design = fpga::Design::parse(sourceFile("designs/pwm/pwm.json"));
    require(design);
    checkEqual(design->statistics().registers, std::size_t{24});  // The phase of 15 bits, the width of 8 and the direction
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    require(chip->configure(std::move(*design), constraints(sourceFile("designs/pwm/tang-nano-4k.cst"))));
    require(chip->setOscillator("45", 27'000'000));
    auto* led = chip->pin("IOT7A");  // The pin 10
    auto* key = chip->pin("IOB5A");  // The pin 15, the key S2
    require(led != nullptr && key != nullptr);
    std::vector<Cycles> changes;
    led->subscribe([&](const Pin&, Cycles at) { changes.push_back(at); });
    // Icarus Verilog 14.0 on designs/pwm/pwm.v, a clock that rises at the cycles 1, 3, 5...: nothing in the first
    // period of 65 536 cycles (a width of 0), then pulses of 256, 512 and 768 cycles, each a step of the width wider.
    chip->run(200'000);
    check(changes == std::vector<Cycles>{65'535, 65'791, 131'071, 131'583, 196'607, 197'375});
    then("the key held holds the width: the next pulses are as wide as the one in progress", [&] {
        key->setExternal(false);
        chip->run(200'000);  // To the cycle 400 000: three more periods, which would have had pulses of 1024, 1280 and 1536
        require(changes.size() == 12);
        checkEqual(changes[7] - changes[6], Cycles{768});
        checkEqual(changes[9] - changes[8], Cycles{768});
        checkEqual(changes[11] - changes[10], Cycles{768});
        checkEqual(changes[8] - changes[6], Cycles{65'536});  // One period of 2^15 clocks
    });
}};

const Scenario theSegmentsDesignShowsDigits{"The design of the 7-segment example shows its digits at the instants the reference simulator gives", {"fpga", "device", "example"}, [] {
    auto design = fpga::Design::parse(sourceFile("designs/segments/segments.json"));
    require(design);
    checkEqual(design->statistics().registers, std::size_t{28});   // The divider of 24 bits and the digit of 4
    checkEqual(design->statistics().memoryBits, std::size_t{112});  // The table of the digits: 16 words of 7 bits
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    require(chip->configure(std::move(*design), constraints(sourceFile("designs/segments/tang-nano-4k.cst"))));
    require(chip->setOscillator("45", 27'000'000));
    // The pins of the segments a to g: 39, 40, 41, 42, 43, 47 and 48.
    const std::vector<Pin*> segments{chip->pin("IOT26A"), chip->pin("IOT26B"), chip->pin("IOT20A"), chip->pin("IOT20B"), chip->pin("IOT17A"), chip->pin("IOT11B"), chip->pin("IOT11A")};
    auto* key = chip->pin("IOB5A");  // The pin 15, the key S2
    require(key != nullptr);
    const auto shown = [&] {
        unsigned pattern = 0;
        for (std::size_t bit = 0; bit < segments.size(); ++bit) {
            require(segments[bit] != nullptr);
            check(segments[bit]->isOutput());
            pattern |= static_cast<unsigned>(segments[bit]->level()) << bit;
        }
        return pattern;
    };
    std::vector<Cycles> changes;
    segments[0]->subscribe([&](const Pin&, Cycles at) { changes.push_back(at); });
    checkEqual(shown(), 0b0111111U);  // 0: every segment but g
    // Icarus Verilog 14.0 on designs/segments/segments.v, a clock that rises at the cycles 1, 3, 5...: the digit 1
    // (the segments b and c) comes at the cycle 26 999 999, the 13 500 000th edge.
    chip->run(27'000'002);
    checkEqual(shown(), 0b0000110U);
    check(changes == std::vector<Cycles>{26'999'999});
    then("the key held holds the digit", [&] {
        key->setExternal(false);
        chip->run(1000);
        checkEqual(shown(), 0b0000110U);
    });
}};

const Scenario theHelloDesignPrintsOnASerialLine{"The design of the serial example prints its message at the instants the reference simulator gives", {"fpga", "device", "example"}, [] {
    auto design = fpga::Design::parse(sourceFile("designs/hello/hello.json"));
    require(design);
    checkEqual(design->statistics().memoryBits, std::size_t{112});  // The ROM of the message: the 14 characters Yosys keeps of its 16 words
    check(design->statistics().inputClocks);
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    require(chip->configure(std::move(*design), constraints(sourceFile("designs/hello/tang-nano-4k.cst"))));
    require(chip->setOscillator("45", 27'000'000));
    auto* tx  = chip->pin("IOB13A");  // The pin 18
    auto* led = chip->pin("IOT7A");
    auto* key = chip->pin("IOB5A");
    require(tx != nullptr && led != nullptr && key != nullptr);
    check(tx->isOutput());
    check(tx->level());  // The line idles high

    std::vector<std::pair<Cycles, bool>> line;
    tx->subscribe([&](const Pin& pin, Cycles at) { line.push_back({at, pin.level()}); });
    const auto levelAt = [&](Cycles at) {
        bool level = true;
        for (const auto& [when, value] : line) {
            if (when > at)
                break;
            level = value;
        }
        return level;
    };
    // 8N1 at 234 clocks a bit, two cycles of the time base a clock: what a receiver reads at the middle of each bit.
    constexpr Cycles bitTime = 2 * 234;
    std::vector<Cycles> starts;
    const auto received = [&](Cycles end) {
        std::string text;
        Cycles      busyUntil = 0;
        starts.clear();
        for (const auto& [at, level] : line) {
            if (level || at < busyUntil || at + 10 * bitTime > end)
                continue;
            starts.push_back(at);
            char character = 0;
            for (int bit = 0; bit < 8; ++bit)
                character = static_cast<char>(character | (levelAt(at + bitTime * static_cast<Cycles>(bit + 1) + bitTime / 2) ? 1 << bit : 0));
            check(levelAt(at + 9 * bitTime + bitTime / 2));  // The stop bit
            text      += character;
            busyUntil  = at + 9 * bitTime + bitTime / 2;
        }
        return text;
    };

    // Icarus Verilog 14.0 on designs/hello/hello.v: the second message begins at its time 13 177 007, the clock rising
    // at 1, 3, 5... as the oscillator of the chip does in cycles of its time base.
    chip->run(13'177'007 + 10 * bitTime + 1);
    checkEqual(received(chip->cycles()), "Hello, FPGA!\r\nH");
    require(starts.size() == 15);
    checkEqual(starts[14], Cycles{13'177'007});
    check(led->level());  // Changed once, at the end of the first gap

    section("the key held down lets the message in progress end, and starts no other", [&] {
        key->setExternal(false);
        chip->run(2 * 13'177'007);
        checkEqual(received(chip->cycles()), "Hello, FPGA!\r\nHello, FPGA!\r\n");
        key->setExternal(true);
        chip->run(11 * bitTime + 2 * bitTime);
        checkEqual(received(chip->cycles()).size(), std::size_t{29});  // Released: the next one begins
    });
}};

const Scenario aDesignIsPlacedByItsConstraints{"The constraints place the ports of a design, or say what does not fit", {"fpga", "device"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    const auto refusedAt = [&](std::string_view text) {
        const auto result = chip->configure(blink(), constraints(text));
        require(!result);
        return result.error().path;
    };
    checkEqual(refusedAt("IO_LOC \"clk\" 45;\nIO_LOC \"nothing\" 10;"), std::string{"/2"});
    checkEqual(refusedAt("IO_LOC \"led\" 5;"), std::string{"/1"});               // A supply pin
    checkEqual(refusedAt("IO_LOC \"led\" 99;"), std::string{"/1"});
    checkEqual(refusedAt("IO_LOC \"led\" 10;\n\nIO_LOC \"clk\" 10;"), std::string{"/3"});  // One pin, two bits
    checkEqual(refusedAt("IO_LOC \"count\" 13;"), std::string{"/1"});            // Four bits: which one?
    checkEqual(refusedAt("IO_LOC \"count[4]\" 13;"), std::string{"/1"});
    checkEqual(refusedAt("IO_LOC \"led[1]\" 13;"), std::string{"/1"});
    // What was refused changed nothing.
    check(chip->design() == nullptr);
    require(chip->configure(blink(), constraints("IO_LOC \"led\" IOT7A;")));  // By the name of the pin
    check(chip->pin("IOT7A")->isOutput());
    check(refusedAt("IO_LOC \"led\" 99;") == "/1");
    check(chip->design() != nullptr);
    check(chip->pin("IOT7A")->isOutput());

    section("a bidirectional port that no tristate buffer drives is an input", [&] {
        auto design = fpga::Design::parse(R"({"modules": {"top": {"ports": {"io": {"direction": "inout", "bits": [2]}}, "cells": {}, "netnames": {}}}})");
        require(design);
        require(chip->configure(std::move(*design), constraints("IO_LOC \"io\" 10;\nIO_PORT \"io\" PULL_MODE=UP;")));
        check(!chip->pin("IOT7A")->isOutput());
        check(chip->pin("IOT7A")->hasPullUp());
        check(chip->design()->level(*chip->design()->findPort("io"), 0));  // The pull-up, read by the design
    });

    section("a design that does not settle stops driving its pins", [&] {
        auto design = fpga::Design::parse(sourceFile("tests/data/fpga/oscillator.json"));
        require(design);
        require(chip->configure(std::move(*design), constraints("IO_LOC \"go\" 13;\nIO_LOC \"q\" 10;")));
        check(chip->settled());
        check(chip->pin("IOT7A")->isOutput());
        chip->pin("IOB4A")->setExternal(true);
        chip->run(1);
        check(!chip->settled());
        check(!chip->pin("IOT7A")->isOutput());  // Released: what it would drive means nothing
        // Restarted with the pin still high, the clock of its registers is high from the start: a level is no edge, and
        // nothing moves.
        chip->reset();
        check(chip->settled());
        check(chip->pin("IOT7A")->isOutput());
    });
}};

const Scenario anOutputThatComesBackToAnInput{"An output wired back to an input is seen at the same instant", {"fpga", "device"}, [] {
    // q is clocked from d; out is NOT in. The circuit wires `out` back to `d`: what the register takes at an edge is
    // what `in` gave at that instant, through the pins.
    auto design = fpga::Design::parse(R"({"modules": {"top": {"ports": {
        "clk": {"direction": "input", "bits": [2]}, "in": {"direction": "input", "bits": [3]}, "out": {"direction": "output", "bits": [4]},
        "d": {"direction": "input", "bits": [5]}, "q": {"direction": "output", "bits": [6]}},
        "cells": {"not": {"type": "$_NOT_", "connections": {"A": [3], "Y": [4]}},
                  "ff": {"type": "$_DFF_P_", "connections": {"C": [2], "D": [5], "Q": [6]}}}, "netnames": {}}}})");
    require(design);
    auto chip = fpga::create("gw1nsr-4c");
    require(chip->configure(std::move(*design), constraints("IO_LOC \"clk\" 45;\nIO_LOC \"in\" 13;\nIO_LOC \"out\" 14;\nIO_LOC \"d\" 15;\nIO_LOC \"q\" 16;")));
    auto* in  = chip->pin("IOB4A");
    auto* out = chip->pin("IOB4B");
    auto* d   = chip->pin("IOB5A");
    auto* q   = chip->pin("IOB6A");
    // The wire of the circuit: `d` follows `out`.
    out->subscribe([&](const Pin& pin, Cycles) { d->setExternal(pin.level()); });
    d->setExternal(out->level());
    check(out->level());  // NOT of a floating input
    require(chip->setOscillator("45", 27'000'000));
    // `in` rises exactly when the clock does, at the cycle 1: out falls, d falls, and the register takes... the level d
    // had before the edge, as a register does: 1.
    (void)chip->schedule(1, [&](Cycles) { in->setExternal(true); });
    chip->run(2);
    check(!out->level());
    check(!d->level());  // Came back through the wire within the same instant
    check(chip->design()->level(*chip->design()->findPort("d"), 0) == d->level());
    chip->run(2);  // The next rising edge, at 3: d is low by then
    check(!q->level());
    check(chip->settled());
}};

const Scenario aDesignDrivesOrReleasesAPort{"A tristate buffer drives a bit of a port or releases it, and the design reads what its pin shows", {"fpga", "design", "tristate"}, [] {
    auto built = fpga::Design::parse(sourceFile("tests/data/fpga/tristate.json"));
    require(built);
    auto& design = *built;
    const auto port = [&](std::string_view name) {
        const auto found = design.findPort(name);
        require(found);
        return *found;
    };
    const auto oe = port("oe"), d = port("d"), sda = port("sda"), seen = port("seen"), q = port("q"), bus = port("bus"), busOe = port("bus_oe");
    checkEqual(design.statistics().releasableBits, std::size_t{4});  // sda, q and the two bits of the bus
    check(design.releasable(sda, 0));
    check(design.releasable(q, 0));
    check(design.releasable(bus, 0) && design.releasable(bus, 1));
    check(!design.releasable(seen, 0));  // The same net as sda, under the name of an output: what the pin shows
    check(!design.releasable(oe, 0));
    check(!design.releasable(sda, 7));   // No such bit
    check(design.drives(seen, 0));       // A bit that is not releasable is always driven
    check(!design.releasable(port("q_seen"), 0));  // The net of q, under another name: what the design reads of it
    checkEqual(design.ports()[sda].direction, fpga::Direction::Inout);

    design.drive(oe, 0, false);
    design.drive(sda, 0, true);  // What the pin shows, released: the pull-up of the board
    require(design.settle());
    then("released, the bits are not driven, and the design reads its pin", [&] {
        check(!design.drives(sda, 0));
        check(!design.drives(q, 0));
        check(!design.level(port("q_seen"), 0));  // A released output reads 0 inside the design
        check(!design.drives(bus, 0) && !design.drives(bus, 1));
        check(design.level(seen, 0));
        design.drive(sda, 0, false);  // Another device pulls the line low
        require(design.settle());
        check(!design.level(seen, 0));
        check(!design.drives(sda, 0));
    });
    then("enabled, each bit is driven with what its buffer is given, whatever the pin shows", [&] {
        design.drive(oe, 0, true);
        design.drive(d, 0, false);
        design.drive(busOe, 0, true);
        require(design.settle());
        check(design.drives(sda, 0));
        check(!design.driven(sda, 0));
        check(design.level(sda, 0));    // The pin still shows the level it was given: its owner has not followed yet
        check(design.drives(q, 0));
        check(design.driven(q, 0));     // A constant 1
        check(design.level(port("q_seen"), 0));  // The design reads the level it drives on its output
        check(design.drives(bus, 0) && design.drives(bus, 1));
        check(design.driven(bus, 0));   // ~d
        check(!design.driven(bus, 1));  // d
        design.drive(d, 0, true);
        require(design.settle());
        check(design.driven(sda, 0));
        check(!design.driven(bus, 0));
        check(design.driven(bus, 1));
    });
    then("a watched bit reports that it is released, or driven otherwise", [&] {
        design.watch(sda, 0);
        (void)design.takeChange();
        design.drive(oe, 0, true);
        require(design.settle());
        check(design.takeChange());   // Enabled
        check(!design.takeChange());
        design.drive(d, 0, true);
        require(design.settle());
        check(design.takeChange());   // What it is given
        design.drive(oe, 0, false);
        require(design.settle());
        check(design.takeChange());   // Released
    });
}};

const Scenario aTristateBufferInsideADesignIsRefused{"A tristate buffer that drives no port, or a bit another one drives, is refused", {"fpga", "design", "tristate"}, [] {
    const auto refused = [](const char* cells, const char* ports) {
        const auto text = std::string{R"({"modules": {"top": {"attributes": {"top": "00000000000000000000000000000001"}, "ports": {)"} + ports + R"(}, "cells": {)" + cells + R"(}, "netnames": {}}}})";
        const auto built = fpga::Design::parse(text);
        require(!built);
        return built.error();
    };
    const char* inside = R"("buffer": {"type": "$tribuf", "parameters": {"WIDTH": "1"}, "connections": {"A": [2], "EN": [3], "Y": [5]}},
                           "and": {"type": "$and", "parameters": {"A_SIGNED": "0", "B_SIGNED": "0", "A_WIDTH": "1", "B_WIDTH": "1", "Y_WIDTH": "1"}, "connections": {"A": [5], "B": [2], "Y": [4]}})";
    const char* ports  = R"("d": {"direction": "input", "bits": [2]}, "oe": {"direction": "input", "bits": [3]}, "y": {"direction": "output", "bits": [4]})";
    const auto  error  = refused(inside, ports);
    checkEqual(error.path, std::string{"/modules/top/cells/buffer"});
    check(error.message.starts_with("A tristate buffer drives a pin"));

    const char* twice = R"("first": {"type": "$tribuf", "parameters": {"WIDTH": "1"}, "connections": {"A": [2], "EN": [3], "Y": [4]}},
                          "second": {"type": "$tribuf", "parameters": {"WIDTH": "1"}, "connections": {"A": [3], "EN": [2], "Y": [4]}})";
    const auto  two   = refused(twice, R"("d": {"direction": "input", "bits": [2]}, "oe": {"direction": "input", "bits": [3]}, "y": {"direction": "inout", "bits": [4]})");
    checkEqual(two.path, std::string{"/modules/top/cells/second"});
    check(two.message.starts_with("Two tristate buffers drive the same bit of the port y"));

    // One buffer of two bits, over a bit of a bidirectional port and a bit of an output.
    const char* mixed = R"("both": {"type": "$tribuf", "parameters": {"WIDTH": "10"}, "connections": {"A": [2, 2], "EN": [3], "Y": [4, 5]}})";
    const auto  split = refused(mixed, R"("d": {"direction": "input", "bits": [2]}, "oe": {"direction": "input", "bits": [3]},
                                         "io": {"direction": "inout", "bits": [4]}, "y": {"direction": "output", "bits": [5]})");
    checkEqual(split.path, std::string{"/modules/top/cells/both"});
    check(split.message.starts_with("A tristate buffer drives bits of a bidirectional port and bits of an output"));
}};

const Scenario aPinIsDrivenOrReleasedByTheDesign{"A pin is driven or released by the design, and a released pin is an input again", {"fpga", "device", "tristate"}, [] {
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/tristate.json"));
    require(design);
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    // The line on the pin 16 with its pull-up, what the design sees of it on the pin 17, the released output on 18,
    // the bus on 19 and 20.
    require(chip->configure(std::move(*design), constraints(R"(IO_LOC "clk" 45;
IO_LOC "oe" 13;
IO_LOC "d" 14;
IO_LOC "sda" 16;
IO_PORT "sda" PULL_MODE=UP;
IO_LOC "seen" 17;
IO_LOC "q" 18;
IO_LOC "bus_oe" 21;
IO_LOC "bus[0]" 19;
IO_LOC "bus[1]" 20;
IO_LOC "lows[0]" 22;
)")));
    require(chip->setOscillator("45", 27'000'000));
    auto* oe = chip->pin("IOB4A");
    auto* d = chip->pin("IOB4B");
    auto* sda = chip->pin("IOB6A");
    auto* seen = chip->pin("IOB6B");
    auto* q = chip->pin("IOB13A");
    auto* bus0 = chip->pin("IOB13B");
    auto* busOe = chip->pin("IOB16B");
    auto* low0 = chip->pin("IOB22A");
    require(oe && d && sda && seen && q && bus0 && busOe && low0);
    oe->setExternal(false);
    d->setExternal(false);
    busOe->setExternal(false);
    chip->run(2);

    then("released, the line is an input held high by its pull-up, and the design sees it high", [&] {
        check(!sda->isOutput());
        check(sda->hasPullUp());
        check(sda->level());
        check(seen->isOutput());
        check(seen->level());
        check(!q->isOutput());     // An output of the design, released: the pin is not driven
        check(!q->hasPullUp());    // And no pull-up was asked for it
        check(!bus0->isOutput());
    });
    then("another device pulls the released line low: the design reads it, and counts the edges it stays low", [&] {
        sda->setExternal(false);
        chip->run(2);
        check(!sda->isOutput());
        check(!seen->level());
        // `lows` counts the rising edges of the clock with the line low: its bit 0 changes at each of them.
        const auto before = low0->level();
        chip->run(2);
        check(low0->level() != before);
        sda->setExternal(std::nullopt);
        chip->run(2);
        check(seen->level());
    });
    then("enabled, the design drives the line with what it is given, and reads what it drives", [&] {
        oe->setExternal(true);
        chip->run(2);
        check(sda->isOutput());
        check(!sda->level());   // d is low
        check(!seen->level());  // Read back from the pin
        check(q->isOutput());
        check(q->level());
        d->setExternal(true);
        chip->run(2);
        check(sda->level());
        check(seen->level());
        // Released again: an input with its pull-up, as before.
        oe->setExternal(false);
        d->setExternal(false);
        chip->run(2);
        check(!sda->isOutput());
        check(sda->hasPullUp());
        check(sda->level());
        check(seen->level());
        check(!q->isOutput());
    });
    then("an oscillator on the pin of a bidirectional bit feeds the design, from its first level", [&] {
        // What the design reads on the bit of its bidirectional port, which a pin shows at the next instant.
        const auto line = *chip->design()->findPort("sda");
        const auto read = [&] { return chip->design()->level(line, 0); };
        check(read());  // The pull-up of the released line
        require(chip->setOscillator("16", 27'000'000));
        check(!read());  // The oscillator starts low: the design is given that level at once, not the level of the pin
        chip->run(1);    // Its first rising edge, at the cycle 1
        check(read());
        check(seen->level());
        chip->reset();
        check(!read());  // Low again from the first instant, though the pin is pulled up
        check(!seen->level());
        require(chip->setOscillator("16", 0));
        check(read());   // The pin again
    });
    then("a reset releases the line until the design drives it again", [&] {
        oe->setExternal(true);
        chip->run(2);
        check(sda->isOutput());
        chip->reset();
        check(sda->isOutput());  // oe is still high on its pin: the design drives the line from its first instant
        oe->setExternal(false);
        chip->run(2);
        check(!sda->isOutput());
    });
}};

const Scenario theIoBuffersOfGowinAreModelled{"A design that instantiates the I/O buffers of Gowin runs on a Gowin chip, which models them", {"fpga", "device", "primitives"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    checkEqual(std::string{chip->family()}, std::string{"gowin.gw1ns-4"});
    // The primitives are those of the vendor: what comes before the first dot of the family.
    require(fpga::primitives("gowin.gw1ns-4") != nullptr);
    check(fpga::primitives("gowin.gw1n-9") == fpga::primitives("gowin.gw1ns-4"));
    check(fpga::primitives("gowin") == fpga::primitives("gowin.gw1ns-4"));
    check(fpga::primitives("lattice.ice40") == nullptr);
    check(fpga::primitives("") == nullptr);
    for (const char* name : {"IBUF", "OBUF", "TBUF", "IOBUF"}) {
        const auto note = info(name);
        check(fpga::primitives("gowin")->module(name) != nullptr);
    }

    const auto netlist = sourceFile("tests/data/fpga/gowin_io.json");
    auto       design  = chip->build(netlist);
    if (!design)
        fail(design.error().path, ": ", design.error().message);
    checkEqual(design->statistics().releasableBits, std::size_t{2});  // The pads of the TBUF and of the IOBUF
    require(chip->configure(std::move(*design), constraints(R"(IO_LOC "pad_in" 13;
IO_LOC "release_n" 14;
IO_LOC "pad_out" 16;
IO_LOC "pad_tri" 17;
IO_LOC "pad_io" 18;
IO_PORT "pad_io" PULL_MODE=UP;
IO_LOC "io_seen" 19;
)")));
    auto* in      = chip->pin("IOB4A");
    auto* release = chip->pin("IOB4B");
    auto* out     = chip->pin("IOB6A");
    auto* tri     = chip->pin("IOB6B");
    auto* io      = chip->pin("IOB13A");
    auto* seen    = chip->pin("IOB13B");
    require(in && release && out && tri && io && seen);

    then("an IBUF and an OBUF are wires: the output pad shows the inverse of the input pad, as the design asks", [&] {
        in->setExternal(true);
        release->setExternal(false);
        chip->run(1);
        check(out->isOutput());
        check(!out->level());
        in->setExternal(false);
        chip->run(1);
        check(out->level());
    });
    then("a TBUF drives its pad while OEN is low, and releases it while OEN is high", [&] {
        in->setExternal(true);
        release->setExternal(false);
        chip->run(1);
        check(tri->isOutput());
        check(tri->level());
        release->setExternal(true);
        chip->run(1);
        check(!tri->isOutput());
        release->setExternal(false);
        in->setExternal(false);
        chip->run(1);
        check(tri->isOutput());
        check(!tri->level());
    });
    then("an IOBUF pulls its pad low or releases it, and its output is what the pad shows", [&] {
        // OEN is `in`: high, the pad is released and its pull-up holds it high; low, the pad is driven with 0.
        in->setExternal(true);
        release->setExternal(false);
        chip->run(1);
        check(!io->isOutput());
        check(io->hasPullUp());
        check(io->level());
        check(seen->level());
        io->setExternal(false);  // Another device on the line
        chip->run(1);
        check(!seen->level());
        io->setExternal(std::nullopt);
        in->setExternal(false);
        chip->run(1);
        check(io->isOutput());
        check(!io->level());
        check(!seen->level());
    });
    then("without the primitives of a vendor, the same netlist is refused at the first of them", [&] {
        const auto alone = fpga::Design::parse(netlist);
        require(!alone);
        check(alone.error().path.starts_with("/modules/gowin_io/cells/"));
        check(alone.error().message.starts_with("Not a module of the netlist, and not a primitive that is modelled: "));
    });
    then("a primitive that is not modelled, or that another chip of the vendor has, is refused by its name", [&] {
        const auto pll = chip->build(R"({"modules": {"top": {"attributes": {"top": "00000000000000000000000000000001"},
            "ports": {"clk": {"direction": "input", "bits": [2]}, "fast": {"direction": "output", "bits": [3]}},
            "cells": {"pll": {"type": "rPLL", "connections": {"CLKIN": [2], "CLKOUT": [3]}}}, "netnames": {}}}})");
        require(!pll);
        checkEqual(pll.error().path, std::string{"/modules/top/cells/pll"});
        check(pll.error().message.ends_with("rPLL (this chip makes its clocks with OSCZ and PLLVR)"));
    });
}};

void checkNear(double value, double expected, double within) {
    const auto note = info(std::format("{} for {}", value, expected));
    check(std::abs(value - expected) <= within);
}

/// A design that makes its clocks inside, on a chip, its 27 MHz given to the port clk.
struct Clocked {
    std::unique_ptr<fpga::Device> chip;

    explicit Clocked(std::string netlist, std::string_view name = "gw1nsr-4c", std::string_view pin = "45") : chip{fpga::create(name)} {
        auto design = chip->build(netlist);
        if (!design)
            fail(design.error().path, ": ", design.error().message);
        require(chip->configure(std::move(*design), constraints("IO_LOC \"clk\" " + std::string{pin} + ";\nIO_LOC \"rst\" 13;\n")));
        require(chip->setOscillator(pin, 27'000'000));
    }
    [[nodiscard]] u64 value(std::string_view signal) const { return chip->design()->signalValue(*chip->design()->findSignal(signal)); }
    [[nodiscard]] fpga::Clocks::Made clock(std::string_view name) const {
        for (auto& one : chip->clocks())
            if (one.name == name)
                return one;
        fail("No clock ", name);
    }
};
/// The netlist of a design with the parameters of its PLL changed: each `"NAME": "bits or text"`.
std::string withParameters(std::string netlist, std::initializer_list<std::pair<std::string_view, std::string_view>> changes) {
    for (const auto& [name, value] : changes) {
        const auto key  = "\"" + std::string{name} + "\": \"";
        const auto from = netlist.find(key, netlist.find("\"type\": \"PLLVR\""));  // Of the cell, not the defaults of its module
        require(from != std::string::npos);
        const auto start = from + key.size();
        netlist.replace(start, netlist.find('"', start) - start, value);
    }
    return netlist;
}

const Scenario aDesignMakesItsClocks{"A design makes its clocks with the oscillator and the PLL of its chip, at their exact ratio and phase", {"fpga", "device", "primitives", "clocks"}, [] {
    // tests/data/fpga/gowin_clocks.v: OSCZ / 10, and a PLLVR that makes 27 MHz x 11 / 4 = 74.25 MHz, its quarter of a
    // period late twin, its eighth and its third; a counter on each.
    Clocked top{sourceFile("tests/data/fpga/gowin_clocks.json")};
    auto&   chip = *top.chip;
    then("each clock is listed at its frequency, and none runs before the design is started", [&] {
        checkEqual(chip.clocks().size(), std::size_t{5});
        checkNear(top.clock("osc.OSCOUT").hz, 25e6, 1e-3);
        checkNear(top.clock("pll.CLKOUT").hz, 74.25e6, 1e-3);
        checkNear(top.clock("pll.CLKOUTP").hz, 74.25e6, 1e-3);
        checkNear(top.clock("pll.CLKOUTD").hz, 74.25e6 / 8, 1e-3);
        checkNear(top.clock("pll.CLKOUTD3").hz, 24.75e6, 1e-3);
        for (const auto& clock : chip.clocks())
            check(clock.problem.empty());
        checkEqual(top.clock("pll.CLKOUT").primitive, std::string{"PLLVR"});
    });
    then("over a hundredth of a second, each counter holds the very number of periods of its clock", [&] {
        chip.pin("IOB4A")->setExternal(false);
        // The PLL gives nothing until it has locked: 64 periods of the clock it is given.
        chip.run(100);
        checkEqual(top.value("fast"), u64{0});
        checkEqual(top.value("locked"), u64{0});
        chip.run(2 * 27 + 100);
        checkEqual(top.value("locked"), u64{1});
        check(top.clock("pll.CLKOUT").running);
        const auto before = std::array{top.value("fast"), top.value("late"), top.value("eighth"), top.value("third"), top.value("inner")};
        chip.run(540'000);  // 10 ms, a whole number of periods of each
        checkEqual(top.value("fast") - before[0], u64{742'500});
        checkEqual(top.value("late") - before[1], u64{742'500});
        checkEqual(top.value("eighth") - before[2], u64{92'812});  // 92,812.5: the half comes with the next hundredth
        checkEqual(top.value("third") - before[3], u64{247'500});
        checkEqual(top.value("inner") - before[4], u64{250'000});
        chip.run(540'000);
        checkEqual(top.value("eighth") - before[2], u64{185'625});
        // However long: no edge is rounded, so nothing adds up.
        chip.run(1'080'000);
        checkEqual(top.value("fast") - before[0], u64{4 * 742'500});
        checkEqual(top.value("inner") - before[4], u64{4 * 250'000});
    });
    then("a trace dates their edges inside a cycle of the chip: a period of 13.468 ns, a quarter of it between the two", [&] {
        fpga::Trace trace;
        for (const char* name : {"clk_fast", "clk_late", "clk_third"})
            require(trace.add(*chip.design(), name));
        chip.record(&trace);
        chip.run(400);
        chip.record(nullptr);
        std::vector<double> rises[3], falls[3];
        (void)trace.read(3, 100'000, [&](const fpga::Trace::Recorded& change) {
            (change.value == "1" ? rises : falls)[change.signal].push_back((static_cast<double>(change.at) + change.within) / 54e6 * 1e9);
        });
        require(rises[0].size() > 100 && rises[1].size() > 100 && rises[2].size() > 30);
        const auto period = 1e3 / 74.25;
        for (std::size_t index = 1; index < 100; ++index)
            checkNear(rises[0][index] - rises[0][index - 1], period, 1e-6);
        const auto first = *std::ranges::find_if(rises[1], [&](double at) { return at > rises[0][0]; });
        checkNear(first - rises[0][0], period / 4, 1e-6);
        // By three: high from a falling edge of its source to the second rising one after it, half of the time.
        const auto up = rises[2][0], down = *std::ranges::find_if(falls[2], [&](double at) { return at > up; });
        checkNear(down - up, 1.5 * period, 1e-6);
        // In a VCD too, in picoseconds.
        check(trace.vcd(chip.clockHz()).contains("clk_late"));
    });
    then("the reset of the PLL stops its clocks at once, and it locks again after it", [&] {
        chip.pin("IOB4A")->setExternal(true);
        chip.run(1);
        checkEqual(top.value("locked"), u64{0});
        check(!top.clock("pll.CLKOUT").running);
        const auto fast = top.value("fast"), inner = top.value("inner");
        chip.run(5400);
        checkEqual(top.value("fast"), fast);
        checkEqual(top.value("inner") - inner, u64{2500});  // The oscillator is not reset by it
        chip.pin("IOB4A")->setExternal(false);
        chip.run(2 * 66);
        checkEqual(top.value("locked"), u64{1});
        check(top.value("fast") > fast);
    });
    then("a chip that is reset starts again from its very first state", [&] {
        const auto run = [&] {
            chip.reset();
            chip.run(12'345);
            return std::array{top.value("fast"), top.value("late"), top.value("third"), top.value("inner")};
        };
        const auto first = run();
        check(first == run());
        check(first[0] > 0);
    });
    then("the clock of the board taken away stops the PLL, which locks on the next one, at its frequency", [&] {
        chip.pin("IOB4A")->setExternal(false);
        chip.run(1000);
        checkEqual(top.value("locked"), u64{1});
        require(chip.setOscillator("45", 0));
        chip.run(1000);
        check(!top.clock("pll.CLKOUT").running);
        checkEqual(top.value("locked"), u64{0});
        check(top.clock("pll.CLKOUT").problem.contains("no oscillator feeds"));
        require(chip.setOscillator("45", 13'500'000));
        chip.run(1000);
        // Half the clock: 37.125 MHz, whose VCO x 16 is under what the chip works at.
        check(!top.clock("pll.CLKOUT").running);
        checkEqual(top.value("locked"), u64{0});
        check(top.clock("pll.CLKOUT").problem.contains("The VCO (CLKOUT x ODIV) would be at 594 MHz, and works from 600 MHz to 1200 MHz"));
        require(chip.setOscillator("45", 27'000'000));
        chip.run(1000);
        check(top.clock("pll.CLKOUT").running);
    });
    then("the oscillator of the chip goes on meanwhile, and a clock given to another pin changes nothing", [&] {
        chip.run(1000);  // Locked
        auto       inner = top.value("inner");
        const auto fast  = top.value("fast");
        require(chip.setOscillator("16", 27'000'000));
        chip.run(5400);
        check(top.clock("pll.CLKOUT").running);
        checkEqual(top.value("inner") - inner, u64{2500});
        checkEqual(top.value("fast") - fast, u64{7425});
        inner = top.value("inner");
        for (const u64 hz : {u64{0}, u64{13'500'000}, u64{27'000'000}}) {
            require(chip.setOscillator("45", hz));
            chip.run(1800);
        }
        // 100 us of a 25 MHz clock: an edge may move by a tick each time, never by a period.
        checkEqual(top.value("inner") - inner, u64{2500});
    });
    then("a stop that is asked for is heard between two edges of a clock made inside", [&] {
        // Without a clock on the board, nothing else than the oscillator of the chip happens in a thousand seconds.
        require(chip.setOscillator("45", 0));
        std::thread asker{[&] {
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            chip.requestStop();
        }};
        const auto result = chip.run(54'000'000'000);
        asker.join();
        check(result.reason == StopReason::Requested);
        check(result.elapsed < 54'000'000'000);
    });
}};

const Scenario theClocksExampleBlinksOnceASecond{"The clocks example blinks its two LEDs once a second, and its key holds the one of the PLL", {"fpga", "device", "clocks"}, [] {
    auto chip   = fpga::create("gw1nsr-4c");
    auto design = chip->build(sourceFile("designs/clocks/clocks.json"));
    if (!design)
        fail(design.error().path, ": ", design.error().message);
    require(chip->configure(std::move(*design), constraints(sourceFile("designs/clocks/tang-nano-4k.cst"))));
    require(chip->setOscillator("45", 27'000'000));
    auto* key = chip->pin("IOB5A");
    require(key);
    key->setExternal(true);
    std::size_t changes[2]{};
    bool        levels[2]{};
    const auto  tenths = [&](int count) {
        changes[0] = changes[1] = 0;
        for (int step = 0; step < count; ++step) {
            chip->run(5'400'000);
            const bool now[2]{chip->pin("IOT7A")->level(), chip->pin("IOT26A")->level()};
            for (int led = 0; led < 2; ++led) {
                changes[led] += now[led] != levels[led] ? 1 : 0;
                levels[led] = now[led];
            }
        }
    };
    tenths(30);
    // Of the PLL, the 93,750th rising edge ends a half second: the first comes as it locks, after 2.4 us, so the edge
    // comes 3 us before the half second. Of the oscillator, whose half second is half a period too long, just after it.
    checkEqual(changes[0], std::size_t{6});
    checkEqual(changes[1], std::size_t{5});
    key->setExternal(false);  // Held: the PLL is in reset, the oscillator is not
    tenths(10);
    checkEqual(changes[0], std::size_t{0});
    checkEqual(changes[1], std::size_t{2});
    key->setExternal(true);
    tenths(10);
    checkEqual(changes[0], std::size_t{2});
}};

const Scenario clocksAtOneInstantAreGivenTogether{"Two clocks that rise together do so for the registers too: each takes what the other had before", {"fpga", "device", "clocks"}, [] {
    // PLL at 54 MHz, twice the clock it is given, without a phase: every edge of clk is one of the PLL. `crossed`
    // takes, at the PLL, the counter of clk.
    Clocked top{withParameters(sourceFile("tests/data/fpga/gowin_clocks.json"), {{"IDIV_SEL", "00000000000000000000000000000000"}, {"FBDIV_SEL", "00000000000000000000000000000001"}})};
    auto&   chip = *top.chip;
    chip.pin("IOB4A")->setExternal(false);
    chip.run(1000);
    require(top.clock("pll.CLKOUT").running);
    checkNear(top.clock("pll.CLKOUT").hz, 54e6, 1e-3);
    fpga::Trace trace;
    require(trace.add(*chip.design(), "slow"));
    require(trace.add(*chip.design(), "crossed"));
    chip.record(&trace);
    chip.run(200);
    chip.record(nullptr);
    std::map<std::string, double, std::less<>> slow, crossed;
    (void)trace.read(2, 10'000, [&](const fpga::Trace::Recorded& change) {
        (change.signal == 0 ? slow : crossed)[std::string{change.value}] = static_cast<double>(change.at) + change.within;
    });
    std::size_t compared = 0;
    for (const auto& [value, at] : slow)
        if (const auto taken = crossed.find(value); taken != crossed.end()) {
            checkNear(taken->second - at, 1.0, 1e-9);  // One period of the PLL later, a cycle here: not at once
            ++compared;
        }
    check(compared > 50);
}};

const Scenario aClockAfterAPllGoesOn{"A PLL that can no longer run leaves alone the clocks that come after it in the design", {"fpga", "device", "clocks"}, [] {
    // The same netlist with the oscillator after the PLL: cells are taken in the order of the file.
    auto       netlist = sourceFile("tests/data/fpga/gowin_clocks.json");
    auto       json    = nlohmann::ordered_json::parse(netlist);
    auto&      cells   = json["modules"]["gowin_clocks"]["cells"];
    const auto osc     = cells["osc"];
    cells.erase("osc");
    cells["osc"] = osc;
    Clocked top{json.dump()};
    auto&   chip = *top.chip;
    chip.pin("IOB4A")->setExternal(false);
    chip.run(1000);
    const auto inner = top.value("inner");
    for (const u64 hz : {u64{0}, u64{27'000'000}, u64{13'500'000}, u64{27'000'000}}) {
        require(chip.setOscillator("45", hz));
        chip.run(1350);
    }
    checkEqual(top.value("inner") - inner, u64{2500});
    check(top.clock("pll.CLKOUT").running);
}};

const Scenario thePllvrFollowsItsRegulator{"A PLLVR whose regulator is off gives no clock", {"fpga", "device", "clocks"}, [] {
    auto json = nlohmann::ordered_json::parse(sourceFile("tests/data/fpga/gowin_clocks.json"));
    json["modules"]["gowin_clocks"]["cells"]["pll"]["connections"]["VREN"] = nlohmann::ordered_json::array({"0"});
    Clocked top{json.dump()};
    top.chip->pin("IOB4A")->setExternal(false);
    top.chip->run(1000);
    checkEqual(top.value("locked"), u64{0});
    checkEqual(top.value("fast"), u64{0});
    check(!top.clock("pll.CLKOUT").running);
}};

const Scenario aPllThatCannotRunSaysWhy{"A PLL set as its chip cannot run it does not lock, and says why", {"fpga", "device", "clocks"}, [] {
    const auto netlist = sourceFile("tests/data/fpga/gowin_clocks.json");
    const auto reason  = [&](std::initializer_list<std::pair<std::string_view, std::string_view>> changes) {
        Clocked top{withParameters(netlist, changes)};
        top.chip->pin("IOB4A")->setExternal(false);
        top.chip->run(2000);
        checkEqual(top.value("locked"), u64{0});
        checkEqual(top.value("fast"), u64{0});
        check(top.value("inner") > 0);  // The rest of the design runs
        return top.clock("pll.CLKOUT").problem;
    };
    check(reason({{"ODIV_SEL", "00000000000000000000000000000010"}}).contains("The VCO (CLKOUT x ODIV) would be at 148.5 MHz"));
    check(reason({{"ODIV_SEL", "00000000000000000000000000000101"}}).contains("ODIV_SEL is one of"));
    check(reason({{"IDIV_SEL", "00000000000000000000000000111111"}}).contains("The phase detector (CLKIN / IDIV) would be at 0.421875 MHz"));
    check(reason({{"CLKFB_SEL", "external"}}).contains("external feedback"));
    check(reason({{"DYN_FBDIV_SEL", "true"}}).contains("DYN_FBDIV_SEL"));
}};

const Scenario thePrimitivesOfTheOtherChip{"The GW1NR-9 makes its clocks with OSC and rPLL, and a PLL takes the clock of another primitive", {"fpga", "device", "clocks"}, [] {
    // tests/data/fpga/gowin_cascade.v: OSC / 10 = 25 MHz into an rPLL x 4, whose CLKOUTD / 100 is 1 MHz.
    Clocked top{sourceFile("tests/data/fpga/gowin_cascade.json"), "gw1nr-9", "52"};
    auto&   chip = *top.chip;
    chip.run(20'000);
    checkNear(top.clock("pll.CLKOUT").hz, 100e6, 1e-3);
    checkNear(top.clock("pll.CLKOUTD").hz, 1e6, 1e-6);
    const auto fast = top.value("fast"), divided = top.value("divided");
    chip.run(540'000);
    checkEqual(top.value("fast") - fast, u64{1'000'000});
    checkEqual(top.value("divided") - divided, u64{10'000});
}};

const Scenario aTraceIsReadAsItRecords{"A trace is read as it records: by the number of its changes, within a limit, a capture at a time", {"fpga", "device", "trace"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip->configure(blink(), constraints(tangNano4k)));
    require(chip->setOscillator("45", 27'000'000));
    chip->pin("IOB5A")->setExternal(true);
    fpga::Trace trace;
    require(trace.add(*chip->design(), "counter"));
    require(trace.add(*chip->design(), "led"));
    checkEqual(std::string{trace.signal(0).name}, std::string{"counter"});
    checkEqual(trace.signal(0).width, u32{4});
    checkEqual(trace.signal(1).width, u32{1});
    check(chip->recording() == nullptr);
    chip->record(&trace);
    check(chip->recording() == &trace);
    const auto epoch = trace.epoch();

    // What a reader gets: the instant, the signal and its value, from the number it asks for.
    struct Seen {
        Cycles      at;
        u32         signal;
        std::string value;
        bool operator==(const Seen&) const = default;
    };
    const auto readFrom = [&](u64 from, std::size_t most, u64& next) {
        std::vector<Seen> seen;
        next = trace.read(from, most, [&](const fpga::Trace::Recorded& change) { seen.push_back({change.at, change.signal, std::string{change.value}}); });
        return seen;
    };
    u64 next = 0;
    check(readFrom(0, 100, next) == std::vector<Seen>{{0, 0, "0000"}, {0, 1, "0"}});  // Where they start from
    checkEqual(next, u64{2});
    chip->run(6);  // Three rising edges, at the cycles 1, 3 and 5
    check(readFrom(next, 2, next) == std::vector<Seen>{{1, 0, "0001"}, {3, 0, "0010"}});  // No more than asked
    checkEqual(next, u64{4});
    check(readFrom(next, 100, next) == std::vector<Seen>{{5, 0, "0011"}});
    check(readFrom(next, 100, next).empty());  // Nothing new
    checkEqual(next, u64{5});
    checkEqual(trace.first(), u64{0});
    checkEqual(trace.next(), u64{5});

    then("a limit lets the oldest changes go, and a reader that is behind starts from the oldest held", [&] {
        trace.limit(3);
        checkEqual(trace.changes(), std::size_t{3});
        checkEqual(trace.first(), u64{2});
        u64 after = 0;
        check(readFrom(0, 100, after) == std::vector<Seen>{{1, 0, "0001"}, {3, 0, "0010"}, {5, 0, "0011"}});
        checkEqual(after, u64{5});
        chip->run(4);  // Two more edges: two more changes, two more gone
        checkEqual(trace.changes(), std::size_t{3});
        checkEqual(trace.first(), u64{4});
        checkEqual(trace.next(), u64{7});
        checkEqual(trace.epoch(), epoch);  // The same capture
        // What the signals were worth before the oldest change held: the counter at 0010, the LED off though its only
        // change, the first one, went long ago.
        check(trace.valuesBefore(trace.first()) == std::vector<std::string>{"0010", "0"});
        check(trace.valuesBefore(0) == std::vector<std::string>{"0010", "0"});
        check(trace.valuesBefore(trace.next()) == std::vector<std::string>{"0101", "0"});
        // The VCD of what is held starts from those values, at the instant of the oldest change held (the cycle 5).
        const auto vcd = trace.vcd(chip->clockHz());
        check(vcd.contains("$enddefinitions $end\n#92593\nb0010 !\n0\"\nb0011 !\n"));
    });
    then("before any change is let go, a reader that starts later is told what the signals were worth", [&] {
        check(trace.valuesBefore(0) == std::vector<std::string>{"", ""});
        check(trace.valuesBefore(2) == std::vector<std::string>{"0000", "0"});
        check(trace.valuesBefore(4) == std::vector<std::string>{"0010", "0"});
    });
    then("a reset starts another capture, numbered from zero", [&] {
        chip->reset();
        check(trace.epoch() != epoch);
        checkEqual(trace.first(), u64{0});
        // The values the signals start from again.
        u64 after = 0;
        check(readFrom(0, 100, after) == std::vector<Seen>{{0, 0, "0000"}, {0, 1, "0"}});
    });
}};

const Scenario aTraceIsHeldByItsTrigger{"A trace armed with a trigger goes on for half of what it holds after the change it waits for, then stops", {"fpga", "device", "trace"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip->configure(blink(), constraints(tangNano4k)));
    require(chip->setOscillator("45", 27'000'000));
    chip->pin("IOB5A")->setExternal(true);
    fpga::Trace trace;
    require(trace.add(*chip->design(), "counter"));
    require(trace.add(*chip->design(), "led"));
    trace.limit(8);
    chip->record(&trace);
    check(!trace.trigger().has_value());
    check(!trace.hit().has_value());
    check(!trace.stopped());
    // An index that names no followed signal arms nothing.
    check(!trace.arm(std::size_t{2}));
    check(!trace.trigger().has_value());
    // The LED, when it comes on: at the eighth rising edge of the clock, the cycle 15.
    require(trace.arm(std::size_t{1}, fpga::Trace::Edge::rising));
    require(trace.trigger().has_value());
    checkEqual(trace.trigger()->signal, std::size_t{1});
    chip->run(14);  // Seven edges: the first values of the capture, and the LED still off, are no rising edge
    check(!trace.hit().has_value());
    chip->run(40);
    require(trace.hit().has_value());
    checkEqual(trace.hit()->at, Cycles{15});
    checkEqual(trace.hit()->number, u64{10});  // Two first values, seven values of the counter, the eighth, then the LED
    // Half of what it holds after the change: four changes, the counter at the cycles 17, 19, 21 and 23. Then nothing.
    check(trace.stopped());
    checkEqual(trace.next(), u64{15});
    checkEqual(trace.first(), u64{7});
    std::vector<Cycles> instants;
    (void)trace.read(0, 100, [&](const fpga::Trace::Recorded& change) { instants.push_back(change.at); });
    check(instants == std::vector<Cycles>{11, 13, 15, 15, 17, 19, 21, 23});
    chip->run(100);
    checkEqual(trace.next(), u64{15});

    then("armed again, it records again and waits for the next change", [&] {
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::falling));
        check(!trace.hit().has_value());
        check(!trace.stopped());
        const auto from = trace.next();
        chip->run(64);  // The counter comes back to zero within sixteen edges: the LED goes off
        require(trace.hit().has_value());
        check(trace.hit()->number >= from);
        check(trace.stopped());
        std::string led;
        (void)trace.read(trace.hit()->number, 1, [&](const fpga::Trace::Recorded& change) { led = std::string{change.value}; });
        checkEqual(led, std::string{"0"});
    });
    then("what a signal did while the capture was stopped is not the change a trigger armed again waits for", [&] {
        // The LED comes on at the cycles 15, 47, 79... and goes off at the cycles 31, 63, 95...; the chip is at the cycle
        // 154, the LED on. Held on the LED going off (the cycle 159), the capture stops four changes later with the LED
        // off. The LED comes on again at the cycles 175 and 207, unseen. Armed then for a rising edge, the capture
        // resumes with the LED on: that is where the signal is, not an edge. The next one is at the cycle 239.
        checkEqual(chip->cycles(), Cycles{154});
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::falling));
        chip->run(64);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{159});
        require(trace.stopped());
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::rising));
        const auto from = trace.next();
        chip->run(4);
        check(!trace.hit().has_value());
        check(trace.next() > from);  // It records again: where the LED and the counter are, then what they do
        chip->run(64);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{239});
    });
    then("armed again just before a change, it is held on that change: the first sample after it", [&] {
        // Held on the LED going off (the cycle 159) and stopped four changes later, the chip at the cycle 174. Armed
        // for a rising edge, with the LED still off: it comes on at the cycle 175, the very next sample.
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::falling));
        chip->run(20);
        require(trace.stopped());
        checkEqual(chip->cycles(), Cycles{174});
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::rising));
        chip->run(2);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{175});
    });
    then("armed again, it is held on a change that brings the signal back to the value last recorded", [&] {
        // Stopped with the LED on (the trigger of the start, on its rising edge, the chip now at the cycle 154 with the
        // LED on again since the cycle 143). Armed for a falling edge: the LED goes off at the cycle 159. Stopped again
        // with the LED off; the LED comes on at 175, unseen. Armed for a falling edge once more at the cycle 190: the LED
        // goes off at the cycle 191, the very next sample, back to the value last recorded.
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::falling));
        chip->run(36);
        require(trace.stopped());
        checkEqual(trace.hit()->at, Cycles{159});
        checkEqual(chip->cycles(), Cycles{190});
        require(trace.arm(std::size_t{1}, fpga::Trace::Edge::falling));
        chip->run(2);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{191});
        std::string led;
        (void)trace.read(trace.hit()->number, 1, [&](const fpga::Trace::Recorded& change) { led = std::string{change.value}; });
        checkEqual(led, std::string{"0"});
    });
    then("the change it was held on is still held when the capture holds very little", [&] {
        // A capture of one change, armed on the counter one cycle before the counter and the LED change together (the
        // cycle 15 of a chip that starts again): the counter is recorded, and the LED, which changes in the same
        // sample, is not, since the limit would let the change of the counter go.
        chip->reset();
        trace.limit(1);
        require(trace.arm(std::nullopt));
        chip->run(14);
        require(trace.arm(std::size_t{0}, fpga::Trace::Edge::change));
        chip->run(2);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{15});
        check(trace.stopped());
        checkEqual(trace.first(), trace.hit()->number);
        checkEqual(trace.next(), trace.hit()->number + 1);
        std::string value;
        (void)trace.read(trace.hit()->number, 1, [&](const fpga::Trace::Recorded& change) { value = std::string{change.value}; });
        checkEqual(value, std::string{"1000"});
    });
    then("any change of a signal of several bits can be waited for, and no trigger lets it record on", [&] {
        require(trace.arm(std::size_t{0}, fpga::Trace::Edge::change));
        chip->run(2);  // One edge: the counter takes another value
        require(trace.hit().has_value());
        require(trace.arm(std::nullopt));
        check(!trace.trigger().has_value());
        check(!trace.hit().has_value());
        const auto from = trace.next();
        chip->run(40);
        check(!trace.stopped());
        check(trace.next() > from + 8);
    });
    then("a value of a signal of several bits can be waited for: the capture is held when the signal takes it", [&] {
        const auto width = trace.signal(0).width;
        const auto bitsOf = [&](unsigned number) {
            std::string bits(width, '0');
            for (u32 bit = 0; bit < width; ++bit)
                if (((number >> bit) & 1U) != 0)
                    bits[width - 1 - bit] = '1';
            return bits;
        };
        // What is not a value of the signal arms nothing, and leaves the trigger there was.
        require(trace.arm(std::size_t{0}, fpga::Trace::Edge::change));
        check(!trace.arm(std::size_t{0}, fpga::Trace::Edge::equals, "1"));               // Not as wide as the signal
        check(!trace.arm(std::size_t{0}, fpga::Trace::Edge::equals, std::string(width, 'x')));
        check(!trace.arm(std::size_t{0}, fpga::Trace::Edge::equals));                    // No value at all
        check(trace.trigger()->edge == fpga::Trace::Edge::change);
        // The value the counter takes six edges from now: nothing before it holds the capture.
        std::string now;
        chip->run(2);
        // The last change of the counter: the LED may have changed after it, at the same edge.
        (void)trace.read(trace.next() >= 2 ? trace.next() - 2 : 0, 2, [&](const fpga::Trace::Recorded& change) {
            if (change.signal == 0)
                now = std::string{change.value};
        });
        require(!now.empty());
        const auto wanted = bitsOf((static_cast<unsigned>(std::stoul(now, nullptr, 2)) + 6U) & ((1U << width) - 1U));
        require(trace.arm(std::size_t{0}, fpga::Trace::Edge::equals, wanted));
        checkEqual(trace.trigger()->value, wanted);
        chip->run(10);  // Five edges
        check(!trace.hit().has_value());
        chip->run(2);   // The sixth
        require(trace.hit().has_value());
        std::string held;
        (void)trace.read(trace.hit()->number, 1, [&](const fpga::Trace::Recorded& change) { held = std::string{change.value}; });
        checkEqual(held, wanted);
        // Another edge of the trigger forgets the value.
        require(trace.arm(std::size_t{0}, fpga::Trace::Edge::rising));
        check(trace.trigger()->value.empty());
    });
    then("a reset starts another capture, in which the trigger still waits", [&] {
        chip->reset();
        check(!trace.hit().has_value());
        check(!trace.stopped());
        require(trace.trigger().has_value());
        chip->run(40);
        require(trace.hit().has_value());
        checkEqual(trace.hit()->at, Cycles{15});
    });
}};

const Scenario theSignalsOfADesignAreTraced{"The internal signals of a design are recorded, and written as a VCD", {"fpga", "device", "trace"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip->configure(blink(), constraints(tangNano4k)));
    require(chip->setOscillator("45", 27'000'000));
    chip->pin("IOB5A")->setExternal(true);

    fpga::Trace trace;
    check(trace.add(*chip->design(), "counter"));
    check(trace.add(*chip->design(), "led"));
    check(!trace.add(*chip->design(), "counter"));  // Followed already
    check(!trace.add(*chip->design(), "nothing"));
    checkEqual(trace.signals(), std::size_t{2});
    chip->record(&trace);
    checkEqual(trace.changes(), std::size_t{2});  // Where they start from
    chip->run(18);  // Nine rising edges: the counter takes nine values, the LED comes on at the eighth
    checkEqual(trace.changes(), std::size_t{2 + 9 + 1});

    const auto vcd = trace.vcd(chip->clockHz());
    check(vcd.starts_with("$version SiliconForge $end\n$timescale 1 ps $end\n$scope module top $end\n"));
    check(vcd.contains("$var wire 4 ! counter [3:0] $end\n"));
    check(vcd.contains("$var wire 1 \" led $end\n"));
    check(vcd.contains("$enddefinitions $end\n#0\nb0000 !\n0\"\n"));
    // The first edge is at the cycle 1 of 54 MHz: 18 519 ps.
    check(vcd.contains("#18519\nb0001 !\n"));
    // The eighth, at the cycle 15: the counter and the LED change together.
    check(vcd.contains("#277778\nb1000 !\n1\"\n"));
    // A day of the board is far from the end of what 64 bits of picoseconds hold.
    fpga::Trace late;
    late.add(*chip->design(), "led");
    late.sample(*chip->design(), chip->clockHz() * 86'400);
    check(late.vcd(chip->clockHz()).contains("#86400000000000000\n"));

    section("a stopped trace records no more, and a cleared one starts again", [&] {
        chip->record(nullptr);
        const auto before = trace.changes();
        chip->run(10);
        checkEqual(trace.changes(), before);
        trace.clear();
        checkEqual(trace.changes(), std::size_t{0});
        chip->record(&trace);
        checkEqual(trace.changes(), std::size_t{2});
    });

    section("a trace sees both edges of a clock, even the one nothing else follows", [&] {
        fpga::Trace clocked;
        require(clocked.add(*chip->design(), "clk"));
        chip->record(&clocked);
        const auto from = clocked.changes();
        chip->run(6);  // Three periods: six edges
        checkEqual(clocked.changes(), from + 6);
        chip->record(nullptr);
        // Without the trace the falling edges are skipped again, and the counter still counts.
        const auto count  = *chip->design()->findPort("count");
        const auto before = chip->design()->value(count);
        chip->run(8);
        checkEqual(chip->design()->value(count), (before + 4) % 16);
        check(chip->design()->level(*chip->design()->findPort("clk"), 0) == false);  // Its level is kept all the same
    });

    section("a reset starts the recording again, from zero", [&] {
        chip->reset();
        checkEqual(trace.changes(), std::size_t{2});
        chip->run(2);
        const auto again = trace.vcd(chip->clockHz());
        check(again.contains("$enddefinitions $end\n#0\nb0000 !\n0\"\n#18519\nb0001 !\n"));
    });

    section("the signals of the instances are in the scope of their instance", [&] {
        auto design = fpga::Design::parse(sourceFile("tests/data/fpga/hierarchy.json"));
        require(design);
        fpga::Trace all;
        all.addAll(*design);
        check(all.signals() > 10);
        require(design->settle());
        all.sample(*design, 0);
        const auto text = all.vcd(1'000'000);
        check(text.contains("$scope module low $end\n"));
        check(text.contains("$scope module high $end\n"));
        check(text.contains(" sum $end\n"));
        check(text.contains(" y [2:0] $end\n"));
        // As many scopes opened as closed.
        const auto count = [&](std::string_view word) {
            std::size_t found = 0;
            for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
                ++found;
            return found;
        };
        checkEqual(count("$scope"), count("$upscope"));
        // The names Yosys gave are left out, unless asked for.
        fpga::Trace hidden;
        hidden.addAll(*design, true);
        check(hidden.signals() >= all.signals());
    });
}};

const Scenario aConstraintsFile{"A Gowin constraints file gives the pin and the pull of each bit", {"fpga", "constraints"}, [] {
    const auto parsed = fpga::Constraints::parseCst(R"(// A comment
IO_PORT "key" PULL_MODE=UP IO_TYPE=LVCMOS18;   # its attributes before its place
IO_LOC  "key" 14;
IO_LOC led[2] IOT7A; IO_LOC "down" 16;
IO_PORT "down" IO_TYPE=LVCMOS33
        PULL_MODE=DOWN DRIVE=8;
IO_PORT "floating" PULL_MODE=UP;
CLOCK_LOC "clk" BUFG;
)");
    require(parsed);
    checkEqual(parsed->pins.size(), std::size_t{3});  // "floating" has no place
    const auto& key = parsed->pins[0];
    checkEqual(key.port, std::string{"key"});
    checkEqual(key.pin, std::string{"14"});
    check(!key.indexed);
    checkEqual(key.pull, fpga::Constraint::Pull::Up);
    checkEqual(key.line, 3);
    const auto& led = parsed->pins[1];
    checkEqual(led.port, std::string{"led"});
    check(led.indexed);
    checkEqual(led.bit, 2);
    checkEqual(led.pin, std::string{"IOT7A"});
    checkEqual(led.pull, fpga::Constraint::Pull::None);
    checkEqual(led.line, 4);
    checkEqual(parsed->pins[2].pull, fpga::Constraint::Pull::Down);
    checkEqual(parsed->pins[2].line, 4);

    const auto refusedAt = [](std::string_view text) {
        const auto result = fpga::Constraints::parseCst(text);
        require(!result);
        return result.error().path;
    };
    checkEqual(refusedAt("IO_LOC \"a\" 1;\nIO_LOC \"b\";"), std::string{"/2"});
    checkEqual(refusedAt("\n\nIO_LOC \"a\" 1"), std::string{"/3"});                    // No semicolon
    checkEqual(refusedAt("IO_LOC \"a 1;"), std::string{"/1"});                         // A quote left open
    checkEqual(refusedAt("IO_LOC \"a[x]\" 1;"), std::string{"/1"});
    checkEqual(refusedAt("IO_LOC \"a\" 1;\nIO_LOC \"a\" 2;"), std::string{"/2"});       // Placed twice
    checkEqual(refusedAt("IO_LOC \"p\" 1,2;"), std::string{"/1"});                     // A differential pair
    checkEqual(refusedAt("IO_PORT \"a\" PULL_MODE=SIDEWAYS;"), std::string{"/1"});
    check(fpga::Constraints::parseCst("").has_value());
    // A port declared [-1:-4] has negative indices.
    const auto negative = fpga::Constraints::parseCst("IO_LOC \"low[-3]\" 10;");
    require(negative);
    checkEqual(negative->pins.front().bit, -3);
}};
