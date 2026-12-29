#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/core/DescriptionError.hpp>

#include <compare>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Components and circuits described in JSON (ADR 0005): `components/<type>/component.json` validated by
/// `schemas/component.schema.json`, `circuits/<name>.json` validated by `schemas/circuit.schema.json`.
namespace siliconforge::circuit {

using LoadError = DescriptionError;

/// Resolves the target of a validated circuit, including projects saved without chip.mcu.
[[nodiscard]] std::string targetMcu(const nlohmann::json& circuit);

/// One hole of a breadboard: "e6" on a terminal strip, "T+12" or "B-3" on a power rail.
struct Hole {
    char     row;       ///< 'a'..'j' on a terminal strip; 'T' (top) or 'B' (bottom) on a power rail.
    char     polarity;  ///< '+' or '-' on a power rail, 0 on a terminal strip.
    unsigned column;    ///< From 1.

    [[nodiscard]] bool isRail() const noexcept {
        return polarity != 0;
    }
    [[nodiscard]] auto operator<=>(const Hole&) const = default;
};

/// Parses the hole syntax of the circuit schema. Returns nullopt for anything else.
[[nodiscard]] std::optional<Hole> parseHole(std::string_view text);

/// Where a part or a wire connects (#129): a hole of the breadboard ("e6", "T+12"), or a point of the board that carries the
/// chip, written "@" and its name ("@D13": `points[].name` of the board, boards/<id>/board.json).
struct Point {
    Hole        hole{};   ///< The hole, when it is not a point of the board.
    std::string board;    ///< The name of the point of the board, without the "@"; empty for a hole.

    [[nodiscard]] bool isBoardPoint() const noexcept {
        return !board.empty();
    }
    [[nodiscard]] auto operator<=>(const Point&) const = default;
};

/// Parses a hole or a point of a board ("@D13": 1 to 16 letters, digits, '+', '_' or '-'). Returns nullopt for anything else.
[[nodiscard]] std::optional<Point> parsePoint(std::string_view text);

/// What a breadboard is (#129): the `board` of a circuit with its defaults. `layout` is `full` (two pairs of rails, any
/// length), `half` (30 columns, rails) or `mini` (17 columns, no rails); `rails` is `both`, `top`, `bottom` or `none`;
/// `railSplit` cuts the rails in the middle (two nets each).
struct BoardShape {
    std::string layout{"full"};
    unsigned    columns{30};
    std::string rails{"both"};
    bool        railSplit{false};

    /// Whether the board has a power rail on that side ('T' or 'B').
    [[nodiscard]] bool hasRails(char side) const noexcept;
    /// Whether the hole exists on this board: the column is within it, and a rail hole has its rail.
    [[nodiscard]] bool contains(const Hole& hole) const noexcept;
    /// The rails of a split board are cut after this column.
    [[nodiscard]] unsigned splitAfter() const noexcept {
        return columns / 2;
    }
};

/// The shape of the `board` object of a circuit (or of a setBoard operation), the defaults filled in.
[[nodiscard]] BoardShape boardShape(const nlohmann::json& board);

/// The boards that carry a chip (#129): `boards/<id>/board.json`, validated by `schemas/board.schema.json`.
class BoardLibrary {
public:
    /// The boards embedded in the binary.
    [[nodiscard]] static const BoardLibrary& builtin();

    /// Validates a board description and adds it: the schema, then the points (no name twice, no hole twice), the pins that
    /// each microcontroller of `mcu` has in its package, the geometry (points within `size`). A board already present is an error.
    std::expected<void, LoadError> add(nlohmann::json board);

    /// Description of a board, nullptr when it is unknown.
    [[nodiscard]] const nlohmann::json*    find(std::string_view id) const noexcept;
    [[nodiscard]] std::vector<std::string> ids() const;
    /// The boards for a microcontroller, by name: `id`, `name`, `description`, `mcu`, `mount`, `size`, `catalog`.
    [[nodiscard]] nlohmann::json catalog(std::string_view mcu = {}) const;
    /// The rendering module of a board (`boards/<id>/render.js`), empty when it has none.
    [[nodiscard]] std::string_view renderer(std::string_view id) const noexcept;
    void                           setRenderer(std::string_view id, std::string script);

private:
    std::map<std::string, nlohmann::json, std::less<>> boards;
    std::map<std::string, std::string, std::less<>>    renderers;
};

/// Schema, then consistency of a board with the microcontrollers it names.
[[nodiscard]] std::expected<void, LoadError> validateBoard(const nlohmann::json& board);

/// The hole of the breadboard that a point stands for in `circuit`: a hole itself, or a point of a plug-in board
/// (`chip.board`), whose pins occupy holes from `chip.column`. Returns nullopt for a point the board does not have.
[[nodiscard]] std::optional<Hole> resolve(const nlohmann::json& circuit, std::string_view point);

/// The shape of the breadboard of a circuit, which a circuit with only a standalone board does not have (#130): no
/// column, no rail, so that no hole exists.
[[nodiscard]] BoardShape boardShapeOf(const nlohmann::json& circuit);
/// The board of `chip.board`, nullptr when the chip stands as its package says (or the board is unknown).
[[nodiscard]] const nlohmann::json* chipBoardOf(const nlohmann::json& circuit);
/// Whether the chip is on a standalone board, laid beside the breadboard: its points are nodes of their own, wired with jumper wires.
[[nodiscard]] bool hasStandaloneBoard(const nlohmann::json& circuit);
/// The voltage the chip of the circuit is fed with (`supplyVoltage` of its description, 5 V for a chip that is not in
/// the catalog): the supply rail of the model is at it, and so is the point of a board that carries that potential.
[[nodiscard]] double chipSupplyVoltage(const nlohmann::json& circuit);
/// `chip.column`, 1 when a standalone board has none.
[[nodiscard]] unsigned chipColumn(const nlohmann::json& circuit);
/// Where a standalone board lies, in hole pitches from the top left corner of the breadboard: `chip.at`, else above the
/// breadboard (one pitch clear) and aligned to its left.
[[nodiscard]] std::pair<int, int> boardPosition(const nlohmann::json& circuit);
/// Where a hole or a point of a standalone board is, in hole pitches (x to the right, y downwards: the rails at the top).
[[nodiscard]] std::optional<std::pair<double, double>> pointPosition(const nlohmann::json& circuit, std::string_view point);
/// The longest wire between two holes, set by the type `wire`, and between a point of a board and anything: the jumper
/// wires of 20 cm that connect a board to a breadboard (#130).
inline constexpr double maximumBoardWire = 60.0;

/// Straight distance between two holes in hole pitches: columns, and rows as they lie on a real board (the rails one
/// pitch apart and two pitches from the strips, a central channel two pitches wide). Limits the length of a wire.
[[nodiscard]] double distance(const Hole& a, const Hole& b);

/// The component types a circuit may use, by type name.
class Library {
public:
    /// The types embedded in the binary: every `components/<type>/component.json` of the source tree.
    [[nodiscard]] static const Library& builtin();

    /// Validates a component description and adds it. A type already present is an error.
    std::expected<void, LoadError> add(nlohmann::json component);
    std::expected<void, LoadError> addFile(const std::filesystem::path& path);

    /// Description of a type, nullptr when it is unknown.
    [[nodiscard]] const nlohmann::json*    find(std::string_view type) const noexcept;
    [[nodiscard]] std::vector<std::string> types() const;

    /// The component catalog of the editor (ADR 0013, decision 9): `categories`, the ordered categories of
    /// `components/catalog.json`, and `types`, each one's `type`, `name`, `description`, `catalog`, `terminals`,
    /// `properties` and `footprint`, sorted by category in that order then by name. A type without `catalog` is put in
    /// the category "uncategorized", then listed last among the categories.
    [[nodiscard]] nlohmann::json catalog() const;

    /// The rendering module of a type (`components/<type>/render.js`), empty when the type has none. Built-in types
    /// carry theirs; setRenderer gives one to a type added with add().
    [[nodiscard]] std::string_view renderer(std::string_view type) const noexcept;
    void                           setRenderer(std::string_view type, std::string script);

private:
    std::map<std::string, nlohmann::json, std::less<>> components;
    std::map<std::string, std::string, std::less<>>    renderers;
};

/// Schema, then consistency: terminals, property defaults and bounds, footprint, model elements and their state, and the
/// catalog entry (a known category, a reference placement of every terminal within the footprint, valid presets).
[[nodiscard]] std::expected<void, LoadError> validateComponent(const nlohmann::json& component);

/// Schema, then consistency with the library: known types, terminals, footprints, holes and property values.
[[nodiscard]] std::expected<void, LoadError> validateCircuit(const nlohmann::json& circuit, const Library& library = Library::builtin());

/// Parses and validates a circuit description.
[[nodiscard]] std::expected<nlohmann::json, LoadError> parseDescription(std::string_view text, const Library& library = Library::builtin());
[[nodiscard]] std::expected<nlohmann::json, LoadError> loadDescription(const std::filesystem::path& path, const Library& library = Library::builtin());

/// Why move() refused to place a component.
struct MoveError {
    enum class Kind { UnknownComponent, Invalid } kind;
    LoadError error;  ///< For Invalid: the JSON Pointer and the rule broken, as validateCircuit reports them.
};

/// The circuit with some terminals of one component moved to other holes, validated: apply() with a "move" operation.
/// `id` is a component id or a wire id ("wire-<n>" is the n-th wire, from 1, of a file whose wires have no id; see
/// identifyWires); `holes` maps terminal names ("a", "anode", "from") to holes ("e6", "T+3"), and the terminals it does
/// not name stay where they are.
[[nodiscard]] std::expected<nlohmann::json, MoveError>
move(nlohmann::json circuit, std::string_view id, const nlohmann::json& holes, const Library& library = Library::builtin());

/// Gives every wire without an `id` its identifier (ADR 0013, decision 4). The explicit identifiers of the components
/// and the wires are reserved first; then each wire without one, in the order of `wires`, gets "wire-<rank>" (from 1)
/// when it is free, otherwise the smallest free "wire-<n>" with n above the number of wires. The reading functions
/// (parseDescription, loadDescription, builtinDescription) and apply() call it: an identifier never changes afterwards.
void identifyWires(nlohmann::json& circuit);

/// Why apply() refused an edit.
struct EditError {
    enum class Kind { UnknownComponent, UnknownType, UnknownOperation, Invalid } kind;
    /// The JSON Pointer and the rule broken. For a rule of the circuit (a hole taken, a value out of bounds) the
    /// pointer is in the resulting circuit, as validateCircuit reports it ("/components/3/at/b"); for a malformed
    /// operation, an unknown id or type, it is in the operation ("/operations/2/id").
    LoadError error;
};

/// A circuit edited by apply().
struct Edited {
    nlohmann::json           circuit;  ///< Validated.
    std::vector<std::string> created;  ///< The ids given to what the operation added, in order.
    /// The parts renamed, from their id before the operation to their id after it (a batch may rename one twice).
    std::map<std::string, std::string> renamed;
};

/// Applies one edit operation, validated by `schemas/circuit-operation.schema.json` (ADR 0013, decision 1):
/// - {"op":"add","type":"led","at":{"anode":"f24","cathode":"f25"},"properties":{"color":"green"}}: adds a component,
///   named by an optional "id", else "<type>-<n>" with the smallest n free; absent properties keep the type's default;
/// - {"op":"remove","ids":["led-1","wire-3"]}: removes components and wires;
/// - {"op":"move","id":"r-d13","holes":{"b":"h20"}}: moves terminals, as move() does;
/// - {"op":"setProperty","id":"r-d13","name":"resistance","value":4700}: sets a property, or the "color" of a wire;
/// - {"op":"setView","id":"tft","view":{"offset":[0,120]}}: sets drawing hints (null removes one);
/// - {"op":"rename","id":"led-1","to":"status-led"}: changes the id of a component or a wire, refused when it is taken;
/// - {"op":"addWire","from":"a13","to":"B-13","color":"black"}: adds a wire, named "wire-<n>" when no "id" is given;
/// - {"op":"setChip","column":8}: slides the chip; refused when a leg would land in a hole taken by a lead or a wire;
///   "board" puts the chip on a board of boards/ (or, null, back on the breadboard);
/// - {"op":"setBoard","board":{"columns":17,"layout":"mini"}}: changes the format or the length of the breadboard; refused,
///   naming every part and wire in the case, when a point of one no longer exists;
/// - {"op":"batch","operations":[...]}: all or none, validated on the final circuit only.
/// Never throws for a malformed operation.
[[nodiscard]] std::expected<Edited, EditError>
apply(nlohmann::json circuit, const nlohmann::json& operation, const Library& library = Library::builtin());

/// Whether a chip of `pins` legs fits at chip.column: on the board, and no lead or wire in a hole of one of its legs. apply()
/// checks it after a setChip for a chip of the catalog; the bridge for a chip described by the user.
[[nodiscard]] std::expected<void, LoadError> checkChipPlacement(const nlohmann::json& circuit, std::size_t pins);

/// A valid circuit with nothing on it: a breadboard of `columns` columns and the chip `mcu` (of the catalog) centred on it.
/// Refused with a JSON Pointer when the board is too short for its package, or the MCU unknown.
/// `pins` gives the package of a chip that is not in the catalog (described by the user), which is then not looked up.
/// With a `board` that stands beside the breadboard (#130), the chip is on that board: the breadboard has `columns` columns
/// (none when `columns` is 0), whatever the package.
[[nodiscard]] std::expected<nlohmann::json, LoadError> empty(std::string_view mcu, unsigned columns, std::string_view name = "Untitled circuit",
                                                             std::optional<std::size_t> pins = std::nullopt, std::string_view board = {});

/// The text of a circuit as the editor saves it (#126), the same bytes for the same circuit:
/// - two spaces of indentation, a member of the circuit per line, the keys in the order of `schemas/circuit.schema.json`
///   (the terminals of `at` in the order their type declares them, the other keys alphabetically);
/// - a component or a wire per line when it fits in 120 columns, otherwise its members on the lines below it, as many on
///   each as fit;
/// - a wire without the id that reading the file gives it again (`wire-<rank>`, see identifyWires);
/// - a newline at the end.
/// The demonstration circuits of `circuits/` (arduino-demo, led-buttons...) were written by hand in this style.
[[nodiscard]] std::string format(const nlohmann::json& circuit, const Library& library = Library::builtin());

/// The starters of the empty state (#126), `circuits/starters/<id>.json` embedded in the binary, by id, in the order of
/// their `rank`. A starter has a `title`, a `description`, the `example` whose firmware it runs (sf.examples), and the
/// `components` and `wires` of a fragment whose holes are written "<pin>:<row>:<offset>" ("D13:h:7"): `offset` columns
/// to the right of the leg of the pin named (a port "PB5" or a label "D13"), in a row seen from a leg above the channel
/// (f to j, rails T+ and T-), mirrored for a leg below it (e to a, rails B+ and B-).
[[nodiscard]] std::vector<std::pair<std::string, nlohmann::json>> builtinStarters();

/// The batch operation that builds `starter` on `circuit`, an empty circuit, for a chip whose package is `package`
/// ({"pins": [{"n", "port", "label", "labels"}]}, Mcu::chipJson). Refused with a JSON Pointer in the starter when a pin
/// it names is not on the chip or a hole beyond the board, or with that of validateCircuit when the circuit it would make
/// is not valid (a leg of the chip in the way, a board too short).
[[nodiscard]] std::expected<nlohmann::json, LoadError> placeStarter(const nlohmann::json& starter, const nlohmann::json& circuit,
                                                                    const nlohmann::json& package, const Library& library = Library::builtin());

/// A circuit embedded in the binary ("arduino-demo"): every `circuits/<name>.json` of the source tree. Throws
/// std::invalid_argument for an unknown name.
[[nodiscard]] nlohmann::json builtinDescription(std::string_view name);
/// Names of the embedded circuits, sorted.
[[nodiscard]] std::vector<std::string> builtinNames();

}  // namespace siliconforge::circuit
