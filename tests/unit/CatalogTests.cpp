// The component catalog of the editor (ADR 0013, decision 9): the catalog entry of a component.json is checked like the
// rest of it, and circuit::Library::catalog() files every type of the library without any other declaration.

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>
#include <siliconforge/circuit/Description.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
const std::filesystem::path sourceDir{SILICONFORGE_SOURCE_DIR};

Json component(std::string_view type) {
    const auto* description = circuit::Library::builtin().find(type);
    require(description);
    return *description;
}

void expectComponentError(const Json& description, std::string_view path, std::string_view message) {
    const auto result = circuit::validateComponent(description);
    require(!result);
    checkEqual(result.error().path, path);
    const auto note = info(result.error().message);
    check(result.error().message.find(message) != std::string::npos);
}

/// The types of a catalog, in its order.
std::vector<std::string> typesOf(const Json& catalog) {
    std::vector<std::string> types;
    for (const auto& entry : catalog.at("types"))
        types.push_back(entry.at("type"));
    return types;
}

/// Every category path of a catalog, in its order: "passives", "passives/resistors"...
std::vector<std::string> pathsOf(const Json& catalog) {
    std::vector<std::string> paths;
    for (const auto& category : catalog.at("categories")) {
        paths.push_back(category.at("id"));
        for (const auto& subcategory : category.value("subcategories", Json::array()))
            paths.push_back(category.at("id").get<std::string>() + "/" + subcategory.at("id").get<std::string>());
    }
    return paths;
}
}  // namespace

const Scenario theCatalogEntryOfAComponentIsChecked{"The catalog entry of a component description is checked with its JSON Pointer", {"circuit", "catalog"}, [] {
    given("the resistor, the potentiometer and the LED as built in", [&] {
        then("their catalog entries are valid", [&] {
            for (const auto* type : {"resistor", "potentiometer", "led"})
                check(circuit::validateComponent(component(type)).has_value());
        });
        when("a category is not in components/catalog.json", [&] {
            auto d                       = component("resistor");
            d["catalog"]["category"]     = "passives/fuses";
            then("it is refused on /catalog/category", [&] { expectComponentError(d, "/catalog/category", "Unknown category: passives/fuses"); });
        });
        when("a category is a top-level one of the catalog", [&] {
            auto d                   = component("resistor");
            d["catalog"]["category"] = "passives";
            then("it is accepted", [&] { check(circuit::validateComponent(d).has_value()); });
        });
        when("a category has three levels", [&] {
            auto d                   = component("resistor");
            d["catalog"]["category"] = "passives/resistors/smd";
            then("the schema refuses it", [&] { expectComponentError(d, "/catalog/category", ""); });
        });
        when("the placement forgets a terminal", [&] {
            auto d = component("potentiometer");
            d["catalog"]["placement"].erase("wiper");
            then("it is refused on /catalog/placement", [&] { expectComponentError(d, "/catalog/placement", "Missing terminal: wiper"); });
        });
        when("the placement names a terminal the type does not have", [&] {
            auto d                              = component("led");
            d["catalog"]["placement"]["gate"] = "f3";
            then("it is refused on that terminal", [&] { expectComponentError(d, "/catalog/placement/gate", "Unknown terminal: gate"); });
        });
        when("the placement puts two terminals in one hole", [&] {
            auto d                          = component("led");
            d["catalog"]["placement"]["cathode"] = "f1";
            then("it is refused on the second one", [&] { expectComponentError(d, "/catalog/placement/cathode", "Hole already used: f1"); });
        });
        when("the placement stretches a resistor beyond its span", [&] {
            auto d                         = component("resistor");
            d["catalog"]["placement"]["b"] = "h20";
            then("it is refused on /catalog/placement", [&] { expectComponentError(d, "/catalog/placement", "outside the footprint"); });
        });
        when("the placement puts the legs of a resistor in two rows", [&] {
            auto d                         = component("resistor");
            d["catalog"]["placement"]["b"] = "g6";
            then("it is refused on /catalog/placement", [&] { expectComponentError(d, "/catalog/placement", "same row"); });
        });
        when("the placement does not follow a fixed footprint", [&] {
            auto d                             = component("potentiometer");
            d["catalog"]["placement"]["wiper"] = "g5";
            then("it is refused on /catalog/placement", [&] { expectComponentError(d, "/catalog/placement", "do not match the footprint"); });
        });
        when("the placement plugs a resistor in a power rail", [&] {
            auto d                         = component("resistor");
            d["catalog"]["placement"]["a"] = "T+1";
            d["catalog"]["placement"]["b"] = "T+6";
            then("it is refused on that terminal", [&] { expectComponentError(d, "/catalog/placement/a", "power rail"); });
        });
        when("a preset leaves the bounds of a property", [&] {
            auto d                                                = component("resistor");
            d["catalog"]["presets"][1]["properties"]["resistance"] = 0;
            then("it is refused on that value", [&] { expectComponentError(d, "/catalog/presets/1/properties/resistance", "out of bounds"); });
        });
        when("a preset sets a property the type does not declare", [&] {
            auto d                                            = component("led");
            d["catalog"]["presets"][0]["properties"]["shape"] = "square";
            then("it is refused on that property", [&] { expectComponentError(d, "/catalog/presets/0/properties/shape", "Unknown property: shape"); });
        });
        when("a preset gives a value outside the allowed ones", [&] {
            auto d                                            = component("led");
            d["catalog"]["presets"][0]["properties"]["color"] = "pink";
            then("it is refused on that value", [&] { expectComponentError(d, "/catalog/presets/0/properties/color", "allowed values"); });
        });
        when("a preset gives a value of another type", [&] {
            auto d                                                 = component("resistor");
            d["catalog"]["presets"][0]["properties"]["resistance"] = "220";
            then("it is refused on that value", [&] { expectComponentError(d, "/catalog/presets/0/properties/resistance", "is a number"); });
        });
        when("the catalog entry has no category", [&] {
            auto d = component("resistor");
            d["catalog"].erase("category");
            then("the schema refuses it", [&] { expectComponentError(d, "/catalog/category", "required property"); });
        });
        when("the catalog entry is removed", [&] {
            auto d = component("resistor");
            d.erase("catalog");
            then("the description stays valid", [&] { check(circuit::validateComponent(d).has_value()); });
        });
    });
}};

const Scenario theBuiltInCatalogFilesEveryType{"The built-in catalog files every type in a category of components/catalog.json", {"circuit", "catalog"}, [] {
    given("the catalog of the built-in library", [&] {
        const auto catalog = circuit::Library::builtin().catalog();
        then("it lists every built-in type once, and none is uncategorized", [&] {
            auto types = typesOf(catalog);
            std::ranges::sort(types);
            checkEqual(types, circuit::Library::builtin().types());
            for (const auto& entry : catalog.at("types")) {
                const auto note = info(entry.at("type").get<std::string>());
                check(entry.at("catalog").at("category") != "uncategorized");
            }
            check(std::ranges::none_of(catalog.at("categories"), [](const Json& category) { return category.at("id") == "uncategorized"; }));
        });
        then("its categories are those of components/catalog.json, in their order", [&] {
            std::ifstream input{sourceDir / "components" / "catalog.json"};
            require(input);
            const auto file = Json::parse(std::string{std::istreambuf_iterator<char>{input}, {}});
            checkEqual(catalog.at("categories"), file.at("categories"));
            const auto paths = pathsOf(catalog);
            checkEqual(paths.front(), "passives");
            check(std::ranges::find(paths, std::string{"opto/leds"}) != paths.end());
            checkEqual(paths.back(), "instruments");
        });
        then("the types are sorted by category, then by name", [&] {
            const auto paths = pathsOf(catalog);
            const auto rank  = [&](const Json& entry) { return std::ranges::find(paths, entry.at("catalog").at("category").get<std::string>()) - paths.begin(); };
            const auto& types = catalog.at("types");
            for (std::size_t i = 1; i < types.size(); ++i) {
                const auto note = info(types[i].at("type").get<std::string>());
                check(rank(types[i - 1]) < rank(types[i])
                      || (rank(types[i - 1]) == rank(types[i]) && types[i - 1].at("name").get<std::string>() <= types[i].at("name").get<std::string>()));
            }
            checkEqual(types.front().at("type"), "resistor");
            checkEqual(types.back().at("catalog").at("category"), "instruments");
        });
        then("each type carries what the editor needs to offer and draw it", [&] {
            const auto& types = catalog.at("types");
            const auto  led   = std::ranges::find_if(types, [](const Json& entry) { return entry.at("type") == "led"; });
            require(led != types.end());
            checkEqual(led->at("name"), "LED");
            checkEqual(led->at("description"), component("led").at("description"));
            checkEqual(led->at("catalog"), component("led").at("catalog"));
            checkEqual(led->at("terminals"), component("led").at("terminals"));
            checkEqual(led->at("properties"), component("led").at("properties"));
            checkEqual(led->at("footprint"), component("led").at("footprint"));
            checkEqual(led->at("state"), component("led").at("state"));  // What animates the preview of the palette (#125)
            const auto wire = std::ranges::find_if(types, [](const Json& entry) { return entry.at("type") == "wire"; });
            require(wire != types.end());
            check(wire->at("state").is_object());
            check(!led->contains("model"));
            for (const auto& entry : types) {
                const auto note = info(entry.at("type").get<std::string>());
                check(entry.at("catalog").contains("placement"));
                check(entry.at("description").is_string());
            }
        });
        then("the common components are the wire, the resistor, the LED, the push button and the potentiometer, in that order", [&] {
            std::vector<std::pair<int, std::string>> ranked;
            for (const auto& entry : catalog.at("types"))
                if (entry.at("catalog").contains("common"))
                    ranked.emplace_back(entry.at("catalog").at("common").get<int>(), entry.at("type").get<std::string>());
            std::ranges::sort(ranked);
            std::vector<std::string> common;
            for (const auto& [rank, type] : ranked)
                common.push_back(type);
            checkEqual(common, std::vector<std::string>{"wire", "resistor", "led", "push-button", "potentiometer"});
            checkEqual(ranked.front().first, 1);
            checkEqual(ranked.back().first, 5);
        });
    });
}};

const Scenario aTypeAddedToALibraryIsInItsCatalog{"A type added to a library is in its catalog without any other declaration", {"circuit", "catalog"}, [] {
    given("a library with the LED and a copy of the resistor without catalog entry", [&] {
        circuit::Library library;
        require(library.add(component("led")));
        auto bare    = component("resistor");
        bare["type"] = "bare-resistor";
        bare["name"] = "Bare resistor";
        bare.erase("catalog");
        require(library.add(bare));
        when("its catalog is built", [&] {
            const auto catalog = library.catalog();
            then("both types are listed, the bare one last in the category uncategorized", [&] {
                checkEqual(typesOf(catalog), std::vector<std::string>{"led", "bare-resistor"});
                checkEqual(catalog.at("types")[0].at("catalog").at("category"), "opto/leds");
                checkEqual(catalog.at("types")[1].at("catalog"), Json{{"category", "uncategorized"}});
                checkEqual(catalog.at("types")[1].at("description"), "");
            });
            then("the category uncategorized is listed after those of components/catalog.json", [&] {
                const auto& categories = catalog.at("categories");
                checkEqual(categories.back().at("id"), "uncategorized");
                checkEqual(categories.back().at("label"), "Uncategorized");
                checkEqual(categories.size(), circuit::Library::builtin().catalog().at("categories").size() + 1);
            });
        });
    });
    given("an empty library", [&] {
        const circuit::Library library;
        then("its catalog has the categories and no type", [&] {
            const auto catalog = library.catalog();
            check(catalog.at("types").empty());
            checkEqual(catalog.at("categories"), circuit::Library::builtin().catalog().at("categories"));
        });
    });
}};

const Scenario componentsCatalogJsonIsValid{"components/catalog.json is valid and names each category once", {"circuit", "catalog", "schema"}, [] {
    given("the categories of the built-in catalog", [&] {
        const auto paths = pathsOf(circuit::Library::builtin().catalog());
        then("they are unique and include those the components name", [&] {
            checkEqual(std::set<std::string>(paths.begin(), paths.end()).size(), paths.size());
            for (const auto* path : {"passives/resistors", "passives/capacitors", "passives/others", "opto/leds", "opto/displays", "inputs/buttons",
                                     "inputs/knobs", "inputs/sensors", "outputs/sound", "outputs/motion", "outputs/power", "logic",
                                     "communication", "connections/wires", "instruments"})
                check(std::ranges::find(paths, path) != paths.end());
        });
    });
}};
