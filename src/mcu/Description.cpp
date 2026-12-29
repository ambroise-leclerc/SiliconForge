#include "EmbeddedDescriptions.hpp"
#include "common/JsonErrors.hpp"
#include <siliconforge/arch/avr/Device.hpp>
#include <siliconforge/arch/fpga/Device.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <algorithm>
#include <bit>
#include <fstream>
#include <set>

namespace siliconforge::mcu {
namespace {
using detail::child;
using detail::fail;
using detail::Json;
using Errors = detail::SchemaErrors;

std::expected<void, LoadError> validateAvr(const Json& d);

/// A family as the table keeps it: with a name of its own, whatever became of the one it was registered with.
struct KnownFamily {
    std::string architecture;
    std::expected<void, LoadError> (*validate)(const Json& description);
    std::unique_ptr<core::Device> (*make)(Json description);
};

std::vector<KnownFamily>& familyTable() {
    static std::vector<KnownFamily> table = [] {
        std::vector<KnownFamily> families;
        families.push_back({"avr", &validateAvr, [](Json description) -> std::unique_ptr<core::Device> {
                                return std::make_unique<avr::Device>(std::move(description));
                            }});
        // A chip without a processor (ADR 0014): loadDevice() builds it, loadJson() refuses it as a microcontroller.
        families.push_back({"fpga", &fpga::validate, [](Json description) -> std::unique_ptr<core::Device> {
                                return std::make_unique<fpga::Device>(std::move(description));
                            }});
        return families;
    }();
    return table;
}

/// The family a description names, as a copy: the table may grow while it validates. One that names none is an AVR one for the schema to refuse; an architecture no
/// family has is an error at "/architecture".
std::expected<KnownFamily, LoadError> familyOf(const Json& d) {
    auto& table = familyTable();
    if (!d.is_object() || !d.contains("architecture") || !d.at("architecture").is_string())
        return table.front();
    const auto name = d.at("architecture").get<std::string>();
    for (const auto& family : table)
        if (family.architecture == name)
            return family;
    return std::unexpected(LoadError{"/architecture", "Unknown architecture: " + name});
}

std::expected<void, LoadError> validateAvr(const Json& d) {
    try {
        if (d.contains("peripherals") && d.at("peripherals").is_array())
            for (std::size_t i = 0; i < d.at("peripherals").size(); ++i) {
                const auto& p = d.at("peripherals")[i];
                if (!p.is_object() || !p.contains("type") || !p.at("type").is_string())
                    continue;
                const std::string type = p.at("type");
                static const std::set<std::string> known{"avr.gpio", "avr.port",   "avr.timer8", "avr.tca",    "avr.usart",
                                                         "avr.usartxt", "avr.spi", "avr.twi",    "avr.adc", "avr.eeprom", "avr.unmodeled"};
                if (!known.contains(type))
                    fail("/peripherals/" + std::to_string(i) + "/type", "Unknown peripheral type: " + type);
            }
        // The same embedded Draft-07 schema is used by the runtime and the CTest validation test.
        static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::schema)};
        Errors                                             errors;
        validator.validate(d, errors);
        if (errors.first)
            return std::unexpected(*errors.first);
        if (d.contains("inputThresholds") && d.at("inputThresholds").at("low").get<double>() > d.at("inputThresholds").at("high").get<double>())
            fail("/inputThresholds/low", "VIL cannot be above VIH");
        const auto& m = d.at("memories");
        for (const auto* n : {"flash", "eeprom"}) {
            const auto size = m.at(n).at("size").get<unsigned>();
            if (!std::has_single_bit(size))
                fail(std::string("/memories/") + n + "/size", "Size must be a power of two");
            if (m.at(n).at("start") != 0)
                fail(std::string("/memories/") + n + "/start", "This AVR memory must start at zero");
        }
        const auto flashSize = m.at("flash").at("size").get<unsigned>();
        const auto page      = m.at("flash").at("pageSize").get<unsigned>();
        if (!std::has_single_bit(page) || page > flashSize)
            fail("/memories/flash/pageSize", "Page size must be a power of two within flash");
        if (flashSize < 2)
            fail("/memories/flash/size", "Flash must contain at least one instruction word");
        if (m.at("registers").at("start") != 0 || m.at("registers").at("size") != 32)
            fail("/memories/registers", "AVR requires 32 general-purpose registers at zero");
        const auto ioStart = m.at("io").at("start").get<unsigned>(), ioSize = m.at("io").at("size").get<unsigned>();
        const auto ramStart = m.at("sram").at("start").get<unsigned>(), ramSize = m.at("sram").at("size").get<unsigned>();
        if (ioStart != avr::DataSpace::registerCount && !(ioStart == 0 && d.at("core") == "avr:AVRxt"))
            fail("/memories/io/start", "I/O must start at 32, or at zero on AVRxt");
        const auto ioLimit = ioStart + ioSize;
        if (ioLimit > ramStart)
            fail("/memories/sram/start", "SRAM overlaps AVR I/O space");
        if (ramStart + ramSize > 65536)
            fail("/memories/sram/size", "AVR data space exceeds 16-bit addressing");
        if (const auto& flash = m.at("flash"); flash.contains("mappedStart")) {
            const auto start = flash.at("mappedStart").get<Address>();
            const auto limit = start + flashSize;
            if (limit > 65536 || start < ioLimit || (start < ramStart + ramSize && ramStart < limit))
                fail("/memories/flash/mappedStart", "Flash alias must fit in data space without overlapping registers, I/O or SRAM");
        }
        const auto pcBytes = d.at("cpu").at("pcBytes").get<unsigned>();
        if (pcBytes != 2 && pcBytes != 3)
            fail("/cpu/pcBytes", "Only two- and three-byte program counters are supported");
        if (flashSize / 2 > (1u << (8 * pcBytes)))
            fail("/cpu/pcBytes", "Program counter cannot address every Flash word");
        std::set<unsigned> addresses, vectorNumbers, physicalNumbers;
        for (const auto& [name, r] : d.at("registers").items()) {
            const auto path = child("/registers", name) + "/address";
            const auto a    = r.at("address").get<unsigned>();
            if (a < ioStart || a >= ioLimit)
                fail(path, "Register address is outside I/O memory");
            if (!addresses.insert(a).second)
                fail(path, "Duplicate register address");
        }
        for (const auto& [name, v] : d.at("vectors").items())
            if (!vectorNumbers.insert(v.get<unsigned>()).second)
                fail(child("/vectors", name), "Duplicate interrupt vector");
        const auto registerRef = [&](const Json& value, const std::string& path) {
            if (!d.at("registers").contains(value.get<std::string>()))
                fail(path, "Unknown register: " + value.get<std::string>());
        };
        std::set<std::string> cpuRegisters;
        for (const char* key : {"spmcsr", "smcr", "spl", "sph", "sreg", "rampz", "eind"}) {
            if (!d.at("cpu").contains(key)) continue;
            const auto path = child("/cpu", key);
            const auto name = d.at("cpu").at(key).get<std::string>();
            registerRef(name, path);
            if ((std::string_view{key} == "smcr" || std::string_view{key} == "spmcsr") && d.at("registers").at(name).at("address") == 0)
                fail(path, "This CPU control cannot be mapped at address zero");
            if (!cpuRegisters.insert(name).second)
                fail(path, "CPU registers must be distinct");
        }
        const auto& cpu = d.at("cpu");
        if (cpu.contains("eind") && pcBytes != 3)
            fail("/cpu/eind", "EIND requires a three-byte program counter");
        const avr::InstructionCapabilities capabilities{
            cpu.contains("rampz"), cpu.contains("eind"), cpu.value("absoluteJump", true), cpu.contains("spmcsr")
        };
        for (const char* instruction : {"call", "jmp", "spm", "elpm", "eicall", "eijmp"})
            if (avr::supportsInstruction(instruction, capabilities) && !d.at("timing").contains(instruction))
                fail(child("/timing", instruction), "Timing is required for an instruction supported by this CPU");
        std::set<std::string> peripheralNames, gpios, pinNames, assignedRegisters;
        for (const auto& p : d.at("package").at("pins")) {
            if (!physicalNumbers.insert(p.at("n").get<unsigned>()).second)
                fail("/package/pins", "Duplicate physical pin number");
        }
        const auto pinCount = d.at("package").at("pins").size();
        if (pinCount % 2 != 0 || *physicalNumbers.rbegin() != pinCount)
            fail("/package/pins", "Package pins must be consecutively numbered from 1, with an even pin count");
        for (std::size_t i = 0; i < d.at("peripherals").size(); ++i) {
            const auto&       p    = d.at("peripherals")[i];
            const auto        path = "/peripherals/" + std::to_string(i);
            const std::string name = p.at("name");
            if (!peripheralNames.insert(name).second)
                fail(path + "/name", "Duplicate peripheral name");
            if (p.at("type") == "avr.gpio" || p.at("type") == "avr.port")
                gpios.insert(name);
            if (p.contains("pins")) {
                for (const auto& n : p.at("pins"))
                    if (!pinNames.insert(n.get<std::string>()).second)
                        fail(path + "/pins", "Pin wired to multiple GPIO bits");
            }
        }
        std::set<std::string> physicalPorts, labels;
        for (const auto& p : d.at("package").at("pins")) {
            if (!p.at("port").is_null() && !physicalPorts.insert(p.at("port").get<std::string>()).second)
                fail("/package/pins", "Duplicate port pin");
            const std::string label = p.at("label");
            if (!label.empty() && !labels.insert(label).second)
                fail("/package/pins", "Duplicate board label");
        }
        for (const auto& n : pinNames)
            if (!physicalPorts.contains(n))
                fail("/package/pins", "Missing GPIO pin: " + n);
        const auto gpioRef = [&](const Json& v, const std::string& path) {
            if (!gpios.contains(v.get<std::string>()))
                fail(path, "Unknown GPIO port: " + v.get<std::string>());
        };
        assignedRegisters = cpuRegisters;
        std::set<std::string> assignedVectors;
        unsigned              adcCount = 0, eepromCount = 0;
        for (std::size_t i = 0; i < d.at("peripherals").size(); ++i) {
            const auto& p    = d.at("peripherals")[i];
            const auto  path = "/peripherals/" + std::to_string(i);
            if (p.at("type") == "avr.unmodeled") {
                if (p.contains("registers"))
                    for (const auto& [key, value] : p.at("registers").items())
                        registerRef(value, path + "/registers/" + key);
                continue;
            }
            for (const auto& [key, value] : p.at("registers").items()) {
                registerRef(value, path + "/registers/" + key);
                if (!assignedRegisters.insert(value.get<std::string>()).second)
                    fail(path + "/registers/" + key, "Register mapped by multiple peripherals");
            }
            const auto vectorRef = [&](const Json& v, const std::string& at) {
                if (!d.at("vectors").contains(v.get<std::string>()))
                    fail(at, "Unknown interrupt vector: " + v.get<std::string>());
                if (d.at("vectors").at(v.get<std::string>()) == 0)
                    fail(at, "Reset is not a peripheral interrupt");
                if (!assignedVectors.insert(v.get<std::string>()).second)
                    fail(at, "Interrupt vector assigned to multiple peripheral sources");
            };
            if (p.contains("vector"))
                vectorRef(p.at("vector"), path + "/vector");
            if (p.contains("vectors"))
                for (const auto& [key, value] : p.at("vectors").items())
                    vectorRef(value, path + "/vectors/" + key);
            if (p.contains("pinControls")) {
                const auto& controls = p.at("pinControls");
                if (controls.size() < p.at("pins").size())
                    fail(path + "/pinControls", "Every pin of the port needs its PINnCTRL register");
                for (std::size_t k = 0; k < controls.size(); ++k) {
                    const auto at = path + "/pinControls/" + std::to_string(k);
                    registerRef(controls[k], at);
                    if (!assignedRegisters.insert(controls[k].get<std::string>()).second)
                        fail(at, "Register mapped by multiple peripherals");
                }
            }
            if (p.at("type") == "avr.tca")
                // A 16-bit register is given by its two bytes; the high byte follows the low one.
                for (const auto& [key, value] : p.at("registers").items())
                    if (key.ends_with('H')) {
                        const auto low = p.at("registers").at(key.substr(0, key.size() - 1) + "L").get<std::string>();
                        if (d.at("registers").at(value.get<std::string>()).at("address").get<unsigned>() !=
                            d.at("registers").at(low).at("address").get<unsigned>() + 1)
                            fail(path + "/registers/" + key, "The high byte of a 16-bit register must follow its low byte");
                    }
            if (p.contains("mcucr")) {
                registerRef(p.at("mcucr"), path + "/mcucr");
                if (cpuRegisters.contains(p.at("mcucr").get<std::string>()))
                    fail(path + "/mcucr", "Register mapped by multiple peripherals");
            }
            if (p.contains("port"))
                gpioRef(p.at("port"), path + "/port");
            if (p.contains("outputs"))
                for (std::size_t k = 0; k < p.at("outputs").size(); ++k)
                    gpioRef(p.at("outputs")[k].at("port"), path + "/outputs/" + std::to_string(k) + "/port");
            if (p.at("type") == "avr.adc") {
                if (++adcCount > 1)
                    fail(path + "/type", "Only one ADC instance is supported by this AVR model");
                if (p.at("bandgapChannel").get<std::size_t>() < p.at("channels").size())
                    fail(path + "/bandgapChannel", "Bandgap channel overlaps an external ADC channel");
                for (const auto& n : p.at("channels"))
                    if (!pinNames.contains(n.get<std::string>()))
                        fail(path + "/channels", "ADC channel is not wired to GPIO");
            }
            if (p.at("type") == "avr.eeprom" && ++eepromCount > 1)
                fail(path + "/type", "Only one EEPROM controller is supported");
        }
        return {};
    } catch (const LoadError& e) {
        return std::unexpected(e);
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}

}  // namespace

bool addFamily(const Family& family) {
    auto& table = familyTable();
    if (!family.validate || !family.make || std::ranges::any_of(table, [&](const KnownFamily& known) { return known.architecture == family.architecture; }))
        return false;
    table.push_back({std::string{family.architecture}, family.validate, family.make});
    return true;
}

std::vector<std::string> families() {
    std::vector<std::string> names;
    for (const auto& family : familyTable())
        names.push_back(family.architecture);
    return names;
}

std::expected<void, LoadError> validate(const Json& d) {
    const auto family = familyOf(d);
    if (!family)
        return std::unexpected(family.error());
    return family->validate(d);
}

std::vector<std::string_view> builtinNames() {
    std::vector<std::string_view> names;
    for (const auto& [name, text] : embedded::descriptions)
        names.push_back(name);
    return names;
}

nlohmann::json builtinDescription(std::string_view name) {
    for (const auto& [known, text] : embedded::descriptions)
        if (known == name)
            return Json::parse(text);
    // A built-in chip of another family: its package is described as that of a microcontroller is, which is what the
    // circuit and the boards read of a description.
    for (const auto known : fpga::builtinNames())
        if (known == name)
            return fpga::builtinDescription(name);
    throw std::invalid_argument("Unknown built-in MCU");
}
std::expected<std::unique_ptr<core::Device>, LoadError> loadDevice(std::string_view text) {
    try {
        auto       d      = Json::parse(text);
        const auto family = familyOf(d);
        if (!family)
            return std::unexpected(family.error());
        if (auto result = family->validate(d); !result)
            return std::unexpected(result.error());
        auto device = family->make(std::move(d));
        if (!device)
            return std::unexpected(LoadError{"/architecture", "This family built no device"});
        return device;
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}
std::expected<std::unique_ptr<Mcu>, LoadError> loadJson(std::string_view text) {
    auto device = loadDevice(text);
    if (!device)
        return std::unexpected(device.error());
    // A microcontroller is a device with a processor (core/Mcu.hpp): what the callers of this function load.
    if (auto* chip = dynamic_cast<Mcu*>(device->get())) {
        (void)device->release();
        return std::unique_ptr<Mcu>{chip};
    }
    return std::unexpected(LoadError{"/architecture", "This description is not that of a microcontroller"});
}
std::expected<std::unique_ptr<Mcu>, LoadError> load(const std::filesystem::path& path) {
    std::ifstream input{path};
    if (!input)
        return std::unexpected(LoadError{"", "Cannot open MCU description: " + path.string()});
    return loadJson(std::string{std::istreambuf_iterator<char>{input}, {}});
}
}  // namespace siliconforge::mcu
