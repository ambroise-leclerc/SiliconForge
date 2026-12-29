#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>  // Before windows.h, which would otherwise bring the older winsock.h.
#include <windows.h>
#endif

/// What a session of the service keeps in its directory (ADR 0012, decision 6, #94), so that it survives the end of its
/// emulation: whoever comes back to its URL finds the microcontroller, the circuit (components moved included), the
/// firmware, the speed, what was set on the components and the settings of the page. The microcontroller then starts
/// again from a reset: there is no snapshot of the core.
///
/// <directory>/session.json holds the state, and names the files it keeps in <directory>/.session/: firmware.hex or
/// firmware.elf (the last firmware loaded), design.json (the last design an FPGA was configured with: its netlist and
/// its constraints, DesignFile.hpp) and mcu.json (a description loaded by the page), or their second place
/// (firmware-2.hex...). Both names are reserved: the editor of the session neither lists nor writes them (`reserved`),
/// so that a file of the project is never taken for the state, nor the state for a file of the project. Every file is written atomically: a temporary
/// file, then a rename. A state that cannot be read, entirely or in part, never prevents the session from opening: it
/// opens with what could be read, and the reading says what was not.
namespace siliconforge::app::session {

/// The format of session.json written by this version. Format 1 (#93) held only the date of the session.
inline constexpr int stateFormat = 2;
/// The settings of the page kept with the session (sf.session.save): opaque JSON, at most this many bytes.
inline constexpr std::size_t pageLimit = 64 * 1024;
/// The largest firmware or MCU description read back: far beyond what a page may send, below what would hurt.
inline constexpr std::uintmax_t fileLimit = 16 * 1024 * 1024;

inline constexpr std::string_view stateFile   = "session.json";
inline constexpr std::string_view filesFolder = ".session";
/// What the editor of a session may not touch (project::Project::reserved).
inline const std::vector<std::string> reserved{std::string{stateFile}, std::string{filesFolder}};
/// The files a state may name, two of each kind: a new firmware or description goes to the one the state on the disk
/// does not name, so that the previous state stays whole until the new session.json replaces it.
inline constexpr std::array<std::string_view, 2> mcuFiles = {"mcu.json", "mcu-2.json"};
inline constexpr std::array<std::string_view, 2> hexFiles = {"firmware.hex", "firmware-2.hex"};
inline constexpr std::array<std::string_view, 2> elfFiles = {"firmware.elf", "firmware-2.elf"};
inline constexpr std::array<std::string_view, 2> designFiles = {"design.json", "design-2.json"};

[[nodiscard]] inline bool oneOf(std::span<const std::string_view> names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

/// The microcontroller: one of the catalog, or the JSON text of a description loaded by the page.
struct SavedMcu {
    std::optional<std::string> catalog;
    std::string                description;  ///< When `catalog` is unset.
};

/// The circuit, described completely: the components moved on the breadboard are where they were left.
struct SavedCircuit {
    nlohmann::json description;  ///< Null for a bare board.
    std::string    name;
    // Where it comes from (#126), without which a session opened again would take its unsaved changes for saved ones.
    std::string origin{};        ///< Empty: not saved (a state written before #233).
    std::string file{};          ///< The file of the project it was read from or saved to, empty when none.
    std::string version{};       ///< The version of that file then.
    bool        unsaved{false};  ///< It differs from what it comes from.
};

/// The last firmware loaded, as it was sent: Intel HEX text or an ELF image. For an FPGA, the last design it was
/// configured with: its netlist and its constraints as one JSON document (DesignFile.hpp).
struct SavedFirmware {
    std::string               name;
    std::vector<std::uint8_t> bytes;  ///< Empty: no firmware.

    [[nodiscard]] bool elf() const { return bytes.size() >= 4 && bytes[0] == 0x7F && bytes[1] == 'E' && bytes[2] == 'L' && bytes[3] == 'F'; }
    /// A design: a JSON document, which neither an Intel HEX text (it starts with ':') nor an ELF image is.
    [[nodiscard]] bool design() const { return !bytes.empty() && bytes[0] == '{'; }
};

/// The state of a session. An unset member is one that was not saved, or not read: the session then takes what a new
/// session starts with.
struct State {
    std::optional<SavedMcu>      mcu;
    std::optional<SavedCircuit>  circuit;
    std::optional<SavedFirmware> firmware;
    std::optional<double>        speed;
    std::optional<bool>          running;
    nlohmann::json               components = nlohmann::json::object();  ///< {"<component>": {"<state>": value}}: what was set by hand.
    nlohmann::json               page;                                   ///< The settings of the page; null for none.
};

/// What reading a session directory gave.
struct Restored {
    State                    state;
    bool                     saved{false};  ///< The directory held a state: false for a session never saved.
    std::string              created;       ///< The date of the session ("2026-11-29T10:00:00Z"); empty when unknown.
    std::vector<std::string> warnings;      ///< What could not be read, in words for the person who opens the session.
};

/// The present date as session.json writes it.
[[nodiscard]] inline std::string timestamp() {
    return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

/// Writes `file` atomically: a temporary file beside it, then a rename over it. Returns false when it cannot.
inline bool writeBytes(const std::filesystem::path& file, std::span<const char> bytes) {
    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream stream{temporary, std::ios::binary | std::ios::trunc};
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (!stream) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
    }
    std::error_code error;
#if defined(_WIN32)
    // Replaces the file in place, as rename() does on POSIX: the state on the disk is always one whole version.
    if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = std::error_code{static_cast<int>(GetLastError()), std::system_category()};
#else
    std::filesystem::rename(temporary, file, error);
#endif
    if (error) {
        std::error_code ignored;  // The rename failed: so does the write, whatever the cleanup gives.
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    return true;
}

inline bool writeFile(const std::filesystem::path& file, std::string_view text) { return writeBytes(file, std::span{text.data(), text.size()}); }

/// The bytes of `file`, at most `fileLimit` of them; nothing when it cannot be read.
[[nodiscard]] inline std::optional<std::string> readFile(const std::filesystem::path& file) {
    std::error_code error;
    const auto      size = std::filesystem::file_size(file, error);
    if (error || size > fileLimit)
        return std::nullopt;
    std::ifstream stream{file, std::ios::binary};
    if (!stream)
        return std::nullopt;
    std::string text{std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}};
    if (stream.bad())
        return std::nullopt;
    return text;
}

namespace detail {

/// Reads one member of the state; what goes wrong becomes a warning naming `what`, and the member stays unset.
template <typename Read>
void member(const nlohmann::json& file, std::string_view key, std::string_view what, Restored& into, Read&& read) {
    const auto found = file.find(key);
    if (found == file.end())
        return;
    try {
        if (auto reason = read(*found); !reason.empty())
            into.warnings.push_back(std::format("The {} of this session could not be read back ({}): it starts with that of a new session.", what, reason));
    } catch (const std::exception& error) {
        into.warnings.push_back(std::format("The {} of this session could not be read back ({}): it starts with that of a new session.", what, error.what()));
    }
}

}  // namespace detail

/// Reads the state of the session kept in `directory`. Never throws: what cannot be read is left unset and said in
/// `warnings`.
[[nodiscard]] inline Restored read(const std::filesystem::path& directory) {
    Restored restored;
    std::error_code error;
    if (!std::filesystem::exists(directory / stateFile, error))
        return restored;
    const auto text = readFile(directory / stateFile);
    nlohmann::json file;
    try {
        if (!text)
            throw std::runtime_error("the file cannot be read");
        file = nlohmann::json::parse(*text);
        if (!file.is_object())
            throw std::runtime_error("it is not a JSON object");
    } catch (const std::exception& failure) {
        restored.warnings.push_back(std::format("The saved state of this session is damaged ({}): it starts as a new session.", failure.what()));
        return restored;
    }
    if (const auto created = file.find("created"); created != file.end() && created->is_string())
        restored.created = created->get<std::string>();
    const auto format = file.find("format");
    if (format == file.end() || !format->is_number_integer()) {
        restored.warnings.push_back("The saved state of this session has no format this version knows: it starts as a new session.");
        return restored;
    }
    const auto version = format->get<int>();
    if (version < stateFormat) {
        restored.warnings.push_back(std::format(
            "This session was saved by an earlier version of SiliconForge (format {}), which kept only its date: it starts as a new session.", version));
        return restored;
    }
    if (version > stateFormat)
        restored.warnings.push_back(std::format(
            "This session was saved by a later version of SiliconForge (format {}): only what this version knows was read back.", version));
    if (!file.contains("saved"))
        return restored;  // Opened, never saved: a new session.
    restored.saved = true;
    auto& state    = restored.state;

    detail::member(file, "mcu", "microcontroller", restored, [&](const nlohmann::json& entry) -> std::string {
        if (!entry.is_object())
            return "not an object";
        if (const auto catalog = entry.find("catalog"); catalog != entry.end()) {
            if (!catalog->is_string())
                return "the name of the catalog is not a string";
            state.mcu = SavedMcu{catalog->get<std::string>(), {}};
            return {};
        }
        const auto name = entry.value("file", std::string{});
        if (!oneOf(mcuFiles, name))
            return "neither a chip of the catalog nor its description file";
        auto description = readFile(directory / filesFolder / name);
        if (!description)
            return std::format("{} is missing", name);
        state.mcu = SavedMcu{std::nullopt, std::move(*description)};
        return {};
    });
    detail::member(file, "circuit", "circuit", restored, [&](const nlohmann::json& entry) -> std::string {
        if (!entry.is_object() || !entry.contains("description") || !(entry.at("description").is_object() || entry.at("description").is_null()))
            return "no description";
        state.circuit = SavedCircuit{entry.at("description"), entry.value("name", std::string{})};
        if (const auto origin = entry.find("origin"); origin != entry.end()) {
            constexpr std::array<std::string_view, 5> origins{"builtin", "file", "loaded", "new", "draft"};
            // A provenance that cannot be read leaves the circuit unsaved: a draft too many rather than one lost.
            const auto member = [&](std::string_view key) {
                const auto found = entry.find(key);
                return found != entry.end() && found->is_string() ? found->get<std::string>() : std::string{};
            };
            const auto unsaved = entry.find("unsaved");
            state.circuit->origin  = origin->is_string() && oneOf(origins, origin->get<std::string>()) ? origin->get<std::string>() : "loaded";
            state.circuit->file    = member("file");
            state.circuit->version = member("version");
            state.circuit->unsaved = unsaved == entry.end() || !unsaved->is_boolean() || unsaved->get<bool>();
        }
        return {};
    });
    detail::member(file, "firmware", "firmware", restored, [&](const nlohmann::json& entry) -> std::string {
        if (entry.is_null()) {
            state.firmware = SavedFirmware{};
            return {};
        }
        if (!entry.is_object())
            return "not an object";
        // Only the two names this version writes: a path read from the file never leaves the directory.
        const auto name = entry.value("file", std::string{});
        if (!oneOf(hexFiles, name) && !oneOf(elfFiles, name) && !oneOf(designFiles, name))
            return "no firmware file";
        auto bytes = readFile(directory / filesFolder / name);
        if (!bytes || bytes->empty())
            return std::format("{} is missing", name);
        state.firmware = SavedFirmware{entry.value("name", std::string{name}), std::vector<std::uint8_t>(bytes->begin(), bytes->end())};
        return {};
    });
    detail::member(file, "speed", "speed", restored, [&](const nlohmann::json& entry) -> std::string {
        if (!entry.is_number() || !std::isfinite(entry.get<double>()) || entry.get<double>() < 0)
            return "not a speed";
        state.speed = entry.get<double>();
        return {};
    });
    detail::member(file, "running", "run state", restored, [&](const nlohmann::json& entry) -> std::string {
        if (!entry.is_boolean())
            return "not a boolean";
        state.running = entry.get<bool>();
        return {};
    });
    detail::member(file, "components", "settings of the components", restored, [&](const nlohmann::json& entry) -> std::string {
        if (!entry.is_object())
            return "not an object";
        for (const auto& [id, states] : entry.items())
            if (states.is_object())
                for (const auto& [name, value] : states.items())
                    if (value.is_number() && std::isfinite(value.get<double>()))
                        state.components[id][name] = value.get<double>();
        return {};
    });
    detail::member(file, "page", "settings of the page", restored, [&](const nlohmann::json& entry) -> std::string {
        if (entry.dump().size() > pageLimit)
            return std::format("more than {} bytes", pageLimit);
        state.page = entry;
        return {};
    });
    return restored;
}

/// Writes the state of a session in its directory, and the files it names. The firmware and the description are
/// written again only when they changed, each time to the file of its kind that the state on the disk does not name:
/// until the new session.json replaces the previous one, the previous state stays whole.
class Writer {
public:
    Writer(std::filesystem::path where, std::string date) : directory(std::move(where)), created(std::move(date)) {
        if (created.empty())
            created = timestamp();
        // The files the state on the disk names: they are not written over.
        try {
            if (const auto text = readFile(directory / stateFile)) {
                const auto file = nlohmann::json::parse(*text);
                if (file.contains("mcu") && file.at("mcu").is_object())
                    committedMcu = file.at("mcu").value("file", std::string{});
                if (file.contains("firmware") && file.at("firmware").is_object())
                    committedFirmware = file.at("firmware").value("file", std::string{});
            }
        } catch (const std::exception&) {
        }
    }

    [[nodiscard]] const std::filesystem::path& path() const { return directory; }

    /// Returns false when a file could not be written; the previous state then stays whole on the disk.
    bool save(const State& state) {
        nlohmann::json file{{"format", stateFormat}, {"created", created}, {"saved", timestamp()}};
        // The files first, session.json last: until it is renamed, the previous one still names the previous files.
        std::string mcuName;
        if (state.mcu) {
            if (state.mcu->catalog)
                file["mcu"] = {{"catalog", *state.mcu->catalog}};
            else {
                mcuName = committedMcu;
                if (committedMcu.empty() || writtenMcu != state.mcu->description) {
                    mcuName = std::string{other(mcuFiles, committedMcu)};
                    if (!folder() || !writeFile(directory / filesFolder / mcuName, state.mcu->description))
                        return false;
                }
                file["mcu"] = {{"file", mcuName}};
            }
        }
        if (state.circuit)
            file["circuit"] = {{"name", state.circuit->name},       {"description", state.circuit->description}, {"origin", state.circuit->origin},
                               {"file", state.circuit->file},       {"version", state.circuit->version},         {"unsaved", state.circuit->unsaved}};
        std::string firmwareName;
        if (state.firmware) {
            if (state.firmware->bytes.empty())
                file["firmware"] = nullptr;
            else {
                const auto& kind = state.firmware->elf() ? elfFiles : state.firmware->design() ? designFiles : hexFiles;
                firmwareName     = committedFirmware;
                if (!oneOf(kind, committedFirmware) || writtenFirmware != state.firmware->bytes) {
                    firmwareName = std::string{other(kind, committedFirmware)};
                    if (!folder() || !writeBytes(directory / filesFolder / firmwareName,
                                    std::span{reinterpret_cast<const char*>(state.firmware->bytes.data()), state.firmware->bytes.size()}))
                        return false;
                }
                file["firmware"] = {{"name", state.firmware->name}, {"file", firmwareName}};
            }
        }
        if (state.speed)
            file["speed"] = *state.speed;
        if (state.running)
            file["running"] = *state.running;
        file["components"] = state.components;
        file["page"]       = state.page;
        if (!writeFile(directory / stateFile, file.dump(2, ' ', true, nlohmann::json::error_handler_t::replace) + "\n"))
            return false;
        // Committed: the files the new state names are the ones not to write over, and the others go.
        committedMcu      = mcuName;
        committedFirmware = firmwareName;
        writtenMcu        = mcuName.empty() ? std::string{} : state.mcu->description;
        writtenFirmware   = firmwareName.empty() ? std::vector<std::uint8_t>{} : state.firmware->bytes;
        std::error_code ignored;
        for (const auto& names : {std::span<const std::string_view>{mcuFiles}, std::span<const std::string_view>{hexFiles},
                                  std::span<const std::string_view>{elfFiles}, std::span<const std::string_view>{designFiles}})
            for (const auto name : names)
                if (name != mcuName && name != firmwareName)
                    std::filesystem::remove(directory / filesFolder / name, ignored);
        return true;
    }

private:
    /// Makes the folder of the files of the state.
    bool folder() const {
        std::error_code error;
        std::filesystem::create_directories(directory / filesFolder, error);
        return !error;
    }

    /// The file of a kind that is not `taken`.
    static std::string_view other(const std::array<std::string_view, 2>& names, std::string_view taken) {
        return names[0] == taken ? names[1] : names[0];
    }

    std::filesystem::path     directory;
    std::string               created;
    std::string               committedMcu;       // The description file the state on the disk names, if any.
    std::string               committedFirmware;  // The firmware file the state on the disk names, if any.
    std::string               writtenMcu;         // What committedMcu holds, as written by this writer.
    std::vector<std::uint8_t> writtenFirmware;    // What committedFirmware holds, as written by this writer.
};

}  // namespace siliconforge::app::session
