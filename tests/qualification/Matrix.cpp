// Qualification matrix (ADR 0006, #27): consolidates the results of the other tools into one page per chip.
//
//   siliconforge_qualification matrix --results build/qualification --out docs/qualification
//
// Reads target-matched cycles, differential and program reports, and the opcodes executed by the
// test suite (coverage/tests) and by the qualification tools (coverage/qualification). Writes <chip>.md, the page,
// <chip>.matrix.json, the same data for tools, and README.md, the summary of every chip. The exit status is 1 when the
// chip is not qualified, unless `--require none` is given.

#include "Qualification.hpp"

#include <siliconforge/arch/avr/Device.hpp>
#include <siliconforge/arch/avr/Opcodes.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace siliconforge::qualification {

namespace {

enum class State { Pass, Exception, Fail, Missing };

std::string_view symbol(State state) {
    switch (state) {
        case State::Pass: return "✅";
        case State::Exception: return "⚠️";
        case State::Fail: return "❌";
        case State::Missing: return "—";
    }
    return "?";
}
std::string_view word(State state) {
    switch (state) {
        case State::Pass: return "pass";
        case State::Exception: return "exception";
        case State::Fail: return "fail";
        case State::Missing: return "missing";
    }
    return "?";
}

State worst(std::initializer_list<State> states) {
    auto result = State::Pass;
    for (const auto state : states)
        result = std::max(result, state);
    return result;
}

struct Cell {
    State       state{State::Missing};
    std::string text;
};

/// What the emulation of each peripheral type leaves out, published with the coverage of every chip.
std::string_view peripheralLimits(std::string_view type) {
    if (type == "avr.timer8")
        return "Horloge externe (CSn = 6 et 7) non modélisée.";
    if (type == "avr.usart")
        return "Mode asynchrone seulement : modes synchrone et SPI maître non modélisés.";
    if (type == "avr.spi")
        return "Maître seulement (#64).";
    if (type == "avr.twi")
        return "Maître seulement.";
    if (type == "avr.port")
        return "Interruptions de broche (ISC, INTFLAGS), inversion (INVEN) et PORTCTRL non modélisés : registres de stockage.";
    if (type == "avr.tca")
        return "Mode partagé (SPLITM), entrées d'événements, ALUPD et sorties en mode NORMAL non modélisés ; horloge du "
               "périphérique égale à celle du CPU.";
    if (type == "avr.usartxt")
        return "Mode asynchrone seulement : synchrone, SPI hôte, RS-485, IrDA, détection de début de trame et bauds "
               "automatiques non modélisés ; horloge du périphérique égale à celle du CPU.";
    if (type == "avr.unmodeled")
        return "Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet.";
    return "";
}

/// The limits of the emulation of a whole chip, beyond those of each instruction and peripheral: what its description
/// leaves out and the sources of truth that were not run for it.
std::vector<std::string> knownLimits(const nlohmann::json& description, bool differential, bool programs, bool consistencyOnly) {
    std::vector<std::string> limits;
    const auto&              cpu      = description.at("cpu");
    // Strings on both sides: MSVC finds a json compared with a string_view ambiguous.
    const auto               unmodeled = [&](std::string_view name) -> bool {
        return std::ranges::any_of(description.at("peripherals"), [&](const nlohmann::json& peripheral) {
            return peripheral.at("name").get<std::string>() == name && peripheral.at("type").get<std::string>() == "avr.unmodeled";
        });
    };
    if (!cpu.value("absoluteJump", true))
        limits.emplace_back("**`call` et `jmp` absents** : comme sur la puce, ils ne font pas partie du jeu d'instructions ; leur "
                            "opcode arrête l'exécution (`InvalidOpcode`) avant de changer l'état. Les vecteurs et les appels "
                            "passent par `rjmp` et `rcall`.");
    if (!cpu.contains("spmcsr"))
        limits.emplace_back("**`spm` absent** : sans registre de contrôle de l'auto-programmation dans la description, l'opcode "
                            "arrête l'exécution (`InvalidOpcode`).");
    if (unmodeled("CLKCTRL")) {
        auto megahertz = std::format("{:.2f}", description.at("clockHz").get<double>() / 1e6);
        std::ranges::replace(megahertz, '.', ',');  // The pages are in French.
        limits.emplace_back(std::format("**Horloge fixe** : CLKCTRL n'est pas émulé ; le CPU et ses périphériques tournent à {} MHz "
                                        "(`clockHz`). Un firmware qui change le prescaler doit changer `clockHz` en conséquence.",
                                        megahertz));
    }
    if (unmodeled("CPUINT"))
        limits.emplace_back("**Contrôleur d'interruptions** : CPUINT n'est pas émulé. Seule sa règle de niveau 0 s'applique : I "
                            "n'est pas effacé à l'entrée du vecteur et une seule interruption est servie jusqu'au `reti`. Il "
                            "n'y a ni niveau 1 ni priorité tournante.");
    if (consistencyOnly)
        limits.emplace_back("**Cycles provisoires** : la table `timing` est contrôlée pour sa cohérence avec le profil, pas "
                            "encore avec la colonne de ce cœur dans l'*AVR Instruction Set Manual*.");
    if (!differential)
        limits.emplace_back("**Pas de différentiel** : la campagne contre simavr n'a pas été exécutée pour cette puce. Ses "
                            "instructions sont exercées par les tests unitaires et par son firmware de recette "
                            "([périphériques par cible](../QUALIFICATION.md#périphériques-par-cible)).");
    if (!programs)
        limits.emplace_back("**Pas de programme compilé** : les programmes de `firmware/qualification/` n'ont pas été compilés "
                            "pour cette puce.");
    return limits;
}

std::string join(const std::set<std::string>& names) {
    std::string result;
    for (const auto& name : names)
        result += (result.empty() ? "" : ", ") + name;
    return result;
}

}  // namespace

int matrix(const Options& options) {
    const std::filesystem::path results = options.get("results", "qualification");
    const std::filesystem::path out     = options.get("out", "docs/qualification");
    const auto                  chip    = options.get("mcu", "atmega328p");
    const auto                  description = mcu::builtinDescription(chip);
    const auto                  name    = description.at("name").get<std::string>();
    const auto                  timing  = description.at("timing");
    avr::Device device(description);
    const auto capabilities = device.avrCore().config().instructions();

    const auto matches = [&](const nlohmann::json& result) {
        if (!result.is_object() || !result.contains("mcu") || !result.at("mcu").is_string())
            return false;
        const auto& target = result.at("mcu").get_ref<const std::string&>();
        return target == chip || target == name;
    };
    const auto readForChip = [&](std::string_view stem) {
        auto result = readJson(results / std::format("{}-{}.json", stem, chip));
        if (matches(result))
            return result;
        result = readJson(results / std::format("{}.json", stem));
        return matches(result) ? result : nlohmann::json();
    };
    const auto cycles = readForChip("cycles");
    const auto differential = readForChip("differential");
    const bool consistencyOnly = cycles.is_object() && cycles.value("mode", "") == "consistency";
    // Older AVRxt reports used the AVRe+ reference and carry no measurement mode.
    const bool qualifiedCycles = cycles.is_object() && !consistencyOnly &&
        (description.at("core") != "avr:AVRxt" || cycles.value("mode", "") == "qualification");
    const auto tests = avr::OpcodeCoverage::merge(results / "coverage" / "tests" / "builtin" / chip);
    const auto tools = avr::OpcodeCoverage::merge(results / "coverage" / "qualification" / "builtin" / chip);
    std::vector<nlohmann::json> programs;
    std::error_code             error;
    for (const auto& entry : std::filesystem::directory_iterator(results / "programs", error))
        if (entry.path().extension() == ".json")
            if (auto program = readJson(entry.path()); matches(program))
                programs.push_back(std::move(program));
    std::ranges::sort(programs, {}, [](const nlohmann::json& p) { return p.value("program", "") + p.value("level", ""); });

    // Decoding ------------------------------------------------------------------------------------------------------------
    unsigned                                   instructionOpcodes = 0, reserved = 0, elsewhere = 0;
    std::map<std::string, std::set<std::string>> aliases;
    std::map<std::string, std::string>         variants;
    std::map<std::string, unsigned>            opcodeCount, testedOpcodes, toolOpcodes;
    for (u32 op = 0; op < 65536; ++op) {
        const auto c = avr::classify(static_cast<u16>(op), capabilities);
        if (c.kind == avr::OpcodeKind::Reserved) {
            ++reserved;
            elsewhere += !c.elsewhere.empty();
            continue;
        }
        ++instructionOpcodes;
        const std::string mnemonic(c.mnemonic);
        variants[mnemonic] = c.variant;
        if (!c.alias.empty())
            aliases[mnemonic].insert(std::string(c.alias));
        ++opcodeCount[mnemonic];
        testedOpcodes[mnemonic] += tests[op] != 0;
        toolOpcodes[mnemonic] += (tests[op] | tools[op]) != 0;
    }

    // One row per entry of the timing table ------------------------------------------------------------------------------
    struct Row {
        std::string mnemonic;
        Cell        decoding{}, semantics{}, flags{}, timing{}, differential{};
        State       overall{State::Missing};
    };
    std::vector<Row> rows;
    unsigned         qualified = 0, withExceptions = 0;
    for (const auto& [mnemonic, entry] : timing.items()) {
        if (!avr::supportsInstruction(mnemonic, capabilities))
            continue;
        Row row;
        row.mnemonic = mnemonic;
        const auto count = opcodeCount[mnemonic];
        row.decoding     = {count > 0 ? State::Pass : State::Fail,
                            std::format("{} opcode{}, {}{}", count, count > 1 ? "s" : "", variants[mnemonic],
                                        aliases.contains(mnemonic) ? std::format(" (alias : {})", join(aliases[mnemonic])) : "")};

        const auto* d = differential.is_object() ? &differential : nullptr;
        const auto  dm = d && d->at("mnemonics").contains(mnemonic) ? d->at("mnemonics").at(mnemonic) : nlohmann::json();
        const bool  excludedHere = d && d->at("excluded").contains(mnemonic);
        const auto  executed     = testedOpcodes[mnemonic] > 0;
        if (!dm.is_null()) {
            const auto runs = dm.at("executions").get<u64>();
            const auto ref  = dm.at("reference").get<u64>();
            row.differential = {runs > 0 ? State::Pass : State::Missing,
                                ref > 0 ? std::format("{} exécutions, {} écarts de simavr expliqués", runs, ref) : std::format("{} exécutions", runs)};
            if (ref > 0)
                row.differential.state = State::Exception;
            row.semantics = {dm.at("semantics").get<u64>() == 0 ? State::Pass : State::Fail, "différentiel"};
            row.flags     = {dm.at("flags").get<u64>() == 0 ? State::Pass : State::Fail, "différentiel"};
            if (dm.at("cycles").get<u64>() != 0)
                row.differential.state = State::Fail;
        } else if (excludedHere) {
            row.differential = {State::Exception, "exclue : " + d->at("excluded").at(mnemonic).get<std::string>()};
            row.semantics    = {executed ? State::Pass : State::Missing, executed ? "tests unitaires" : "non exercée"};
            row.flags        = {executed ? State::Pass : State::Missing, executed ? "tests unitaires" : "non exercée"};
        }
        if (qualifiedCycles && cycles.at("instructions").contains(mnemonic)) {
            const auto& c      = cycles.at("instructions").at(mnemonic);
            const auto  status = c.at("status").get<std::string>();
            std::string values;
            for (const auto& item : c.at("cases"))
                if (item.contains("measured"))
                    values += (values.empty() ? "" : " / ") + std::to_string(item.at("measured").get<int>());
            row.timing = {status == "pass" ? State::Pass : status == "exception" ? State::Exception : State::Fail, values};
        }
        row.overall = worst({row.decoding.state, row.semantics.state, row.flags.state, row.timing.state, row.differential.state});
        qualified += row.overall == State::Pass || row.overall == State::Exception;
        withExceptions += row.overall == State::Exception;
        rows.push_back(std::move(row));
    }

    unsigned passedPrograms = 0;
    for (const auto& program : programs)
        passedPrograms += program.value("status", "") == "pass";
    unsigned testedMnemonics = 0;
    for (const auto& row : rows)
        testedMnemonics += testedOpcodes[row.mnemonic] > 0;
    const bool complete = qualified == rows.size() && passedPrograms == programs.size() && !programs.empty() && qualifiedCycles && differential.is_object();
    unsigned   emulatedPeripherals = 0;
    for (const auto& peripheral : description.at("peripherals"))
        emulatedPeripherals += peripheral.at("type") != "avr.unmodeled";
    const auto level    = complete ? (withExceptions ? "qualifié, avec exceptions documentées" : "qualifié") : "partiellement qualifié";

    // Page ----------------------------------------------------------------------------------------------------------------
    std::filesystem::create_directories(out);
    std::ofstream page(out / (chip + ".md"));
    page << std::format("# Qualification du cœur : {}\n\n", name);
    page << "<!-- Généré par `cmake --build build --target qualification` (ADR 0006). Ne pas modifier à la main. -->\n\n";
    page << std::format("**Niveau : {}.** {} instructions sur {} qualifiées, dont {} avec une exception documentée ; "
                        "{} programmes compilés sur {} réussis ; {} périphériques émulés sur {} décrits.\n\n",
                        level, qualified, rows.size(), withExceptions, passedPrograms, programs.size(), emulatedPeripherals,
                        description.at("peripherals").size());
    page << "## Sources de vérité\n\n";
    page << std::format("- **Décodage** : les 65 536 opcodes sont classés, {} instructions et {} réservés ({} sont des instructions "
                        "d'autres cœurs : EIJMP, ELPM, DES…). Un opcode réservé arrête l'exécution (`InvalidOpcode`). La "
                        "classification est recoupée avec le désassembleur de binutils (`avr-objdump`).\n",
                        instructionOpcodes, reserved, elsewhere);
    if (differential.is_object())
        page << std::format("- **Différentiel** : {} programmes aléatoires (graine {}, {} éléments chacun), {} instructions comparées "
                            "après chacune avec {} : registres, SREG, SP, PC, SRAM et cycles. {} divergence(s) inexpliquée(s).\n",
                            differential.at("programs").get<u64>(), differential.at("seed").get<u64>(),
                            differential.at("length").get<u64>(), differential.at("instructions").get<u64>(),
                            differential.at("reference").get<std::string>(), differential.at("unexplained").get<u64>());
    else
        page << "- **Différentiel** : non exécuté (simavr demande avr-libc et un hôte Unix).\n";
    if (consistencyOnly)
        page << "- **Cycles** : contrôle de cohérence avec le profil. Validation des timings avec le manuel AVRxt en attente.\n";
    if (qualifiedCycles)
        page << std::format("- **Cycles** : {} scénarios, un par cas de la table `timing` (branchement pris, saut d'un ou deux "
                            "mots, accès SRAM ou registres), comparés à la description et à l'*{}* ; chacun des {} opcodes "
                            "exécuté une fois depuis l'état de reset.\n",
                            cycles.at("scenarios").get<u64>(), cycles.at("reference").get<std::string>(), cycles.at("opcodes").get<u64>());
    page << std::format("- **Programmes compilés** : {} variantes (`firmware/qualification/`, `-O0`, `-O2`, `-Os`) rendant leur "
                        "verdict sur les octets réservés 0xFC à 0xFF.\n",
                        programs.size());
    page << std::format("- **Couverture des tests** : {} instructions sur {} exécutées par la suite de tests unitaires et "
                        "d'intégration ; la colonne *Opcodes* compte les encodages distincts exercés par les tests, puis par "
                        "l'ensemble de la qualification.\n\n",
                        testedMnemonics, rows.size());

    page << "## Matrice\n\n";
    page << "✅ vérifié · ⚠️ exception documentée · ❌ en défaut · — non mesuré\n\n";
    page << "| Instruction | Décodage | Sémantique | Flags | Cycles | Différentiel | Opcodes (tests / qualification) |\n";
    page << "| --- | --- | --- | --- | --- | --- | --- |\n";
    for (const auto& row : rows) {
        const auto cell = [](const Cell& c) { return std::format("{} {}", symbol(c.state), c.text); };
        page << std::format("| `{}` | {} | {} | {} | {} | {} | {} / {} sur {} |\n", row.mnemonic, cell(row.decoding), cell(row.semantics),
                            cell(row.flags), cell(row.timing), cell(row.differential), testedOpcodes[row.mnemonic],
                            toolOpcodes[row.mnemonic], opcodeCount[row.mnemonic]);
    }

    page << "\n## Programmes compilés\n\n| Programme | -O0 | -O2 | -Os |\n| --- | --- | --- | --- |\n";
    std::map<std::string, std::map<std::string, nlohmann::json>> byProgram;
    for (const auto& program : programs)
        byProgram[program.at("program")][program.at("level")] = program;
    for (const auto& [program, levels] : byProgram) {
        page << std::format("| `{}` |", program);
        for (const auto* optimisation : {"O0", "O2", "Os"}) {
            const auto it = levels.find(optimisation);
            if (it == levels.end()) {
                page << " — |";
                continue;
            }
            const bool ok = it->second.at("status") == "pass";
            page << std::format(" {} {} vérifications, {} cycles |", ok ? "✅" : "❌", it->second.at("checks").get<unsigned>(),
                                it->second.at("cycles").get<u64>());
        }
        page << '\n';
    }

    page << "\n## Périphériques\n\n"
            "Les périphériques de la description, émulés par une fabrique de l'architecture ou réduits à leurs registres "
            "([format des descriptions](../MCU-DESCRIPTIONS.md)). Leurs tests sont listés dans le "
            "[guide de la qualification](../QUALIFICATION.md#périphériques-par-cible).\n\n"
            "| Périphérique | Modèle | État | Limites documentées |\n| --- | --- | --- | --- |\n";
    std::set<std::string> coreRegisters;  // SP, SREG, the sleep control...: registers the CPU core itself implements.
    for (const auto& [key, value] : description.at("cpu").items())
        if (value.is_string())
            coreRegisters.insert(value.get<std::string>());
    for (const auto& peripheral : description.at("peripherals")) {
        const auto type     = peripheral.at("type").get<std::string>();
        const bool emulated = type != "avr.unmodeled";
        std::set<std::string> ofCore;
        const auto registers = peripheral.value("registers", nlohmann::json::object());  // Named: items() of a temporary would dangle.
        for (const auto& [key, value] : registers.items())
            if (coreRegisters.contains(value.get<std::string>()))
                ofCore.insert(value.get<std::string>());
        const auto limits = ofCore.empty() ? std::string{peripheralLimits(type)}
                                           : std::format("{} : registres du cœur du CPU ; les autres sont de stockage simple.", join(ofCore));
        page << std::format("| {} | `{}` | {} | {} |\n", peripheral.at("name").get<std::string>(), type,
                            emulated ? "✅ émulé" : ofCore.empty() ? "⚠️ registres seuls" : "⚠️ en partie dans le cœur", limits);
    }

    const auto knownList = differential.is_object() ? differential.at("knownReferenceDivergences") : nlohmann::json::array();
    std::map<std::string, std::pair<std::set<std::string>, u64>> reasons;
    for (const auto& known : knownList) {
        auto& reason = reasons[known.at("reason").get<std::string>()];
        reason.first.insert(known.at("mnemonic").get<std::string>());
        reason.second += known.at("occurrences").get<u64>();
    }
    page << "\n## Exceptions\n\n";
    for (const auto& [reason, which] : reasons)
        page << std::format("- **Écart de simavr** ({} ; {} occurrences dans cette campagne) : {}\n", join(which.first), which.second, reason);
    if (qualifiedCycles) {
        for (const auto& [mnemonic, c] : cycles.at("instructions").items())
            if (c.contains("exception"))
                page << std::format("- **Cycles de `{}`** : {}\n", mnemonic, c.at("exception").get<std::string>());
        for (const auto& stall : cycles.at("peripheralStalls"))
            page << std::format("- **`{}`** : {} cycles de plus. {}\n", stall.at("instruction").get<std::string>(),
                                stall.at("extra").get<unsigned>(), stall.at("reason").get<std::string>());
    }
    if (differential.is_object())
        for (const auto& [mnemonic, reason] : differential.at("excluded").items())
            page << std::format("- **`{}` hors différentiel** : {}\n", mnemonic, reason.get<std::string>());
    // What is known not to match the chip, read from its description and from the evidence that is missing (#103).
    const auto limits = knownLimits(description, differential.is_object(), !programs.empty(), consistencyOnly);
    for (const auto& limit : limits)
        page << "- " << limit << "\n";
    page << "\nLes encodages que le manuel déclare indéfinis (`LD r26, X+`, `ST X+, r26`…) sont exécutés de façon "
            "déterministe mais ne sont pas comparés.\n";
    page.close();

    // Data for tools, and the summary of every chip --------------------------------------------------------------------------
    nlohmann::json data{{"mcu", name}, {"level", level}, {"qualified", qualified}, {"instructions", rows.size()},
                        {"exceptions", withExceptions}, {"programs", programs.size()}, {"programsPassed", passedPrograms},
                        {"limits", limits}, {"peripherals", nlohmann::json::array()}, {"rows", nlohmann::json::array()}};
    for (const auto& peripheral : description.at("peripherals"))
        data["peripherals"].push_back({{"name", peripheral.at("name")}, {"type", peripheral.at("type")},
                                       {"emulated", peripheral.at("type") != "avr.unmodeled"}});
    for (const auto& row : rows)
        data["rows"].push_back({{"mnemonic", row.mnemonic}, {"decoding", word(row.decoding.state)}, {"semantics", word(row.semantics.state)},
                                {"flags", word(row.flags.state)}, {"cycles", word(row.timing.state)},
                                {"differential", word(row.differential.state)}, {"testedOpcodes", testedOpcodes[row.mnemonic]},
                                {"opcodes", opcodeCount[row.mnemonic]}});
    writeJson(out / (chip + ".matrix.json"), data);

    std::ofstream index(out / "README.md");
    index << "# Qualification des cœurs\n\n"
             "<!-- Généré par `cmake --build build --target qualification` (ADR 0006). Ne pas modifier à la main. -->\n\n"
             "Méthode : [ADR 0006](../adr/0006-qualification-coeur.md) et [guide de la qualification](../QUALIFICATION.md).\n\n"
             "| Puce | Cœur | Niveau | Instructions | Programmes compilés | Périphériques émulés |\n| --- | --- | --- | --- | --- | --- |\n";
    auto targets = mcu::available();
    std::ranges::sort(targets);
    for (const auto target : targets) {
        const auto summary = readJson(out / std::format("{}.matrix.json", target));
        if (!summary.is_object())
            continue;
        const auto profile = mcu::builtinDescription(target);
        const auto peripherals = summary.value("peripherals", nlohmann::json::array());
        const auto emulated    = std::ranges::count_if(peripherals, [](const nlohmann::json& p) { return p.value("emulated", false); });
        index << std::format("| [{}]({}.md) | {} | {} | {} / {} | {} / {} | {} / {} |\n",
                             summary.at("mcu").get<std::string>(), target, profile.at("core").get<std::string>(),
                             summary.at("level").get<std::string>(), summary.at("qualified").get<unsigned>(),
                             summary.at("instructions").get<unsigned>(), summary.at("programsPassed").get<unsigned>(),
                             summary.at("programs").get<unsigned>(), emulated, peripherals.size());
    }
    index.close();

    std::cout << std::format("{}: {} ({} / {} instructions, {} / {} programs) -> {}\n", name, level, qualified, rows.size(),
                             passedPrograms, programs.size(), (out / (chip + ".md")).string());
    // --require none: the page of a chip that is not qualified yet is published all the same (`qualification` target).
    return complete || options.get("require", "qualified") == "none" ? 0 : 1;
}

}  // namespace siliconforge::qualification
