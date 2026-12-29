#include <siliconforge/mcu/Registry.hpp>
#include <nlohmann/json.hpp>
#include <siliconforge/arch/fpga/Device.hpp>
#include <siliconforge/mcu/atmega328p/Atmega328p.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <map>

namespace siliconforge::mcu {

namespace {
struct Entry {
    std::string_view                     name;
    std::function<std::unique_ptr<Mcu>()> factory;
};

class BuiltinDevice final : public avr::Device {
public:
    explicit BuiltinDevice(std::string_view id) : Device(builtinDescription(id), 0, id) {}
};

// Integrated descriptions and the additional descriptions discovered at startup.
std::vector<Entry>& entries() {
    // The default chip first, then every other mcus/<name>.json that was embedded, by name (#303).
    static std::vector<Entry> list = [] {
        // Each entry is moved in: a list of initializers would copy its function, which GCC 16 then reports as read
        // before it is set (-Wmaybe-uninitialized).
        std::vector<Entry> built;
        built.push_back(Entry{defaultName, [] { return std::make_unique<Atmega328p>(); }});
        for (const auto name : builtinNames())
            if (name != defaultName)
                built.push_back(Entry{name, [name]() -> std::unique_ptr<Mcu> {
                                     // An AVR chip is built as a built-in target; a chip of another family by the family
                                     // its description names, as a description loaded from a file is.
                                     const auto description = builtinDescription(name);
                                     if (description.value("architecture", std::string{"avr"}) == "avr")
                                         return std::make_unique<BuiltinDevice>(name);
                                     auto loaded = loadJson(description.dump());
                                     return loaded ? std::move(*loaded) : nullptr;
                                 }});
        return built;
    }();
    return list;
}

bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
}
}  // namespace

std::vector<std::pair<std::filesystem::path, LoadError>> addPath(const std::filesystem::path& directory) {
    // Catalog discovery is a startup operation; factories own the validated descriptions, so later edits cannot change a catalog entry.
    static std::map<std::string, std::string>                descriptions;
    std::vector<std::pair<std::filesystem::path, LoadError>> errors;
    std::error_code                                          ec;
    std::filesystem::directory_iterator                      files{directory, ec};
    if (ec) {
        errors.emplace_back(directory, LoadError{"", ec.message()});
        return errors;
    }
    std::vector<std::filesystem::path> paths;
    const std::filesystem::directory_iterator end;
    while (files != end) {
        const auto path = files->path();
        if (files->is_regular_file(ec) && path.extension() == ".json")
            paths.push_back(path);
        if (ec) {
            errors.emplace_back(path, LoadError{"", ec.message()});
            ec.clear();
        }
        files.increment(ec);
        if (ec) {
            errors.emplace_back(directory, LoadError{"", ec.message()});
            break;
        }
    }
    std::ranges::sort(paths);
    for (const auto& path : paths) {
        std::ifstream stream{path};
        if (!stream) {
            errors.emplace_back(path, LoadError{"", "Cannot open MCU description"});
            continue;
        }
        std::string text{std::istreambuf_iterator<char>{stream}, {}};
        auto        device = loadJson(text);
        if (!device) {
            errors.emplace_back(path, device.error());
            continue;
        }
        std::string name{(*device)->name()};
        std::ranges::transform(name, name.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        const bool duplicate = std::ranges::any_of(entries(), [&](const Entry& e) {
            return equalsIgnoringCase(e.name, name);
        });
        if (duplicate) {
            errors.emplace_back(path, LoadError{"/name", "Duplicate MCU name: " + name});
            continue;
        }
        auto [it, inserted] = descriptions.emplace(name, std::move(text));
        entries().push_back({it->first, [text = it->second]() -> std::unique_ptr<Mcu> {
                                 auto result = loadJson(text);
                                 return result ? std::move(*result) : nullptr;
                             }});
    }
    return errors;
}

std::unique_ptr<Mcu> create(std::string_view name) {
    for (const auto& entry : entries())
        if (equalsIgnoringCase(entry.name, name))
            return entry.factory();
    return nullptr;
}

std::unique_ptr<core::Device> createDevice(std::string_view name) {
    if (auto chip = create(name))
        return chip;
    return fpga::create(name);
}

std::vector<std::string_view> availableDevices() {
    auto names = available();
    for (const auto name : fpga::builtinNames())
        names.push_back(name);
    return names;
}

std::vector<std::string_view> available() {
    std::vector<std::string_view> names;
    for (const auto& entry : entries())
        names.push_back(entry.name);
    return names;
}

}  // namespace siliconforge::mcu
