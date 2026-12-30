#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/core/DescriptionError.hpp>

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/// The manifest of a project (ADR 0014, decision 5, #306): `siliconforge.json` at the root of its directory says what
/// the project targets (a microcontroller or an FPGA, on a chip or on a board), where its sources are, how it is built
/// and what is loaded. A project without a manifest is a microcontroller project, as before there were manifests.
///
/// Nothing here runs a command or loads a file: the manifest is read and checked, against its schema
/// (schemas/project.schema.json), against the catalogue of the chips and of the boards, and for files that stay inside
/// the directory.
namespace siliconforge::project {

inline constexpr std::string_view manifestName = "siliconforge.json";
inline constexpr int              formatVersion = 1;
/// A manifest larger than this is refused unread.
inline constexpr std::size_t maxManifestBytes = 256 * 1024;

struct Manifest {
    /// False for the manifest a project without a file is given: a microcontroller project, with nothing else said.
    bool                     declared{false};
    std::string              environment{"mcu"};  ///< "mcu" or "fpga"
    std::string              chip;                ///< The chip of the catalogue; the one its board carries when it names none
    std::string              board;               ///< The board that carries it, when the project names one
    std::vector<std::string> sources;
    std::string              top;
    std::vector<std::string> build;
    std::vector<std::string> program;      ///< The commands that put what was built in the real chip
    std::string              firmware;     ///< What a microcontroller project loads
    std::string              design;       ///< What an FPGA project loads: its netlist...
    std::string              constraints;  ///< ...and the constraints that place it
    std::string              usage;        ///< The report of what the design uses of the chip (Yosys, `stat -json`)
    std::string              timing;       ///< The report of place and route (nextpnr, `--report`)

    /// As the file says it, with the chip its board gave it: what sf.project gives the page.
    [[nodiscard]] nlohmann::json toJson() const;
};

/// Reads and checks the text of a manifest. What is wrong is said with its JSON Pointer: not JSON, another format
/// version, the schema, an environment its chip is not of, a chip or a board the catalogue does not have, a board
/// that does not carry the chip, a file outside the directory, a firmware for an FPGA or a design for a microcontroller.
[[nodiscard]] std::expected<Manifest, DescriptionError> parse(std::string_view text);

/// The manifest of the project in `directory`: its `siliconforge.json`, or the manifest of a project that has none.
/// A file that cannot be read, is larger than maxManifestBytes, or is a link (it would lead outside the directory), is
/// an error at the path "". The link is looked for before the file is opened: a caller that must hold against a
/// directory that changes meanwhile (the service) reads the text with its own confined reader and calls parse().
[[nodiscard]] std::expected<Manifest, DescriptionError> read(const std::filesystem::path& directory);

/// Whether `file` names a file inside a project: relative, with forward slashes, no "." or ".." part, no drive, no
/// empty part. What a manifest may name.
[[nodiscard]] bool isInside(std::string_view file) noexcept;

}  // namespace siliconforge::project
