#include "common/JsonErrors.hpp"
#include <siliconforge/arch/fpga/Constraints.hpp>

#include <algorithm>
#include <charconv>

namespace siliconforge::fpga {
namespace {
using detail::fail;

/// The words of a statement: separated by blanks, a quoted name is one word, without its quotes.
std::vector<std::string> words(std::string_view statement, const std::string& at) {
    std::vector<std::string> result;
    std::size_t              index = 0;
    while (index < statement.size()) {
        const auto c = statement[index];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++index;
            continue;
        }
        if (c == '"') {
            const auto end = statement.find('"', index + 1);
            if (end == std::string_view::npos)
                fail(at, "A quoted name is not closed");
            result.emplace_back(statement.substr(index + 1, end - index - 1));
            index = end + 1;
            continue;
        }
        const auto end = std::min(statement.find_first_of(" \t\r\n\"", index), statement.size());
        result.emplace_back(statement.substr(index, end - index));
        index = end;
    }
    return result;
}

/// "led[3]" is the bit 3 of led; "led" is led.
void name(std::string_view text, Constraint& constraint, const std::string& at) {
    const auto open = text.find('[');
    if (open == std::string_view::npos) {
        constraint.port = std::string{text};
        return;
    }
    const auto digits = text.substr(open + 1, text.size() - open - 2);
    int        bit    = 0;  // Signed: a port can be declared [-1:-4]
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), bit);
    if (text.back() != ']' || digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size())
        fail(at, "The bit of a port is written port[3]: " + std::string{text});
    constraint.port    = std::string{text.substr(0, open)};
    constraint.bit     = bit;
    constraint.indexed = true;
}
}  // namespace

std::expected<Constraints, DescriptionError> Constraints::parseCst(std::string_view text) {
    try {
        Constraints result;
        // The comments go first: `//` and `#` to the end of the line. The lines are kept, to say where an error is.
        std::string clean{text};
        for (std::size_t index = 0; index < clean.size(); ++index) {
            if (clean[index] != '#' && !(clean[index] == '/' && index + 1 < clean.size() && clean[index + 1] == '/'))
                continue;
            while (index < clean.size() && clean[index] != '\n')
                clean[index++] = ' ';
        }
        std::size_t from = 0;
        int         line = 1;
        while (from < clean.size()) {
            const auto end       = std::min(clean.find(';', from), clean.size());
            const auto statement = std::string_view{clean}.substr(from, end - from);
            // The line of the first word of the statement.
            const auto first = statement.find_first_not_of(" \t\r\n");
            const auto here  = line + static_cast<int>(std::ranges::count(statement.substr(0, std::min(first, statement.size())), '\n'));
            const auto at    = "/" + std::to_string(here);
            const auto parts = words(statement, at);
            line += static_cast<int>(std::ranges::count(statement, '\n'));
            from = end + 1;
            if (parts.empty())
                continue;
            if (end == clean.size())
                fail(at, "A statement ends with a semicolon");
            if (parts[0] == "IO_LOC") {
                if (parts.size() < 3)
                    fail(at, "IO_LOC names a port and its pin");
                if (parts[2].find(',') != std::string::npos)
                    fail(at, "A differential pair is not supported: " + parts[2]);
                Constraint constraint;
                name(parts[1], constraint, at);
                constraint.pin  = parts[2];
                constraint.line = here;
                const auto same = [&](const Constraint& other) { return other.port == constraint.port && other.bit == constraint.bit && !other.pin.empty(); };
                if (std::ranges::any_of(result.pins, same))
                    fail(at, "This bit is placed twice: " + parts[1]);
                // An IO_PORT of this bit read before its IO_LOC gave its pull.
                if (const auto known = std::ranges::find_if(result.pins, [&](const Constraint& other) {
                        return other.port == constraint.port && other.bit == constraint.bit;
                    });
                    known != result.pins.end()) {
                    known->pin     = constraint.pin;
                    known->line    = here;
                    known->indexed = constraint.indexed;
                } else
                    result.pins.push_back(std::move(constraint));
            } else if (parts[0] == "IO_PORT") {
                if (parts.size() < 2)
                    fail(at, "IO_PORT names a port");
                Constraint constraint;
                name(parts[1], constraint, at);
                auto known = std::ranges::find_if(result.pins, [&](const Constraint& other) { return other.port == constraint.port && other.bit == constraint.bit; });
                if (known == result.pins.end()) {
                    constraint.line = here;
                    result.pins.push_back(std::move(constraint));
                    known = result.pins.end() - 1;
                }
                for (std::size_t index = 2; index < parts.size(); ++index)
                    if (parts[index].starts_with("PULL_MODE=")) {
                        const auto mode = std::string_view{parts[index]}.substr(10);
                        if (mode != "UP" && mode != "DOWN" && mode != "NONE" && mode != "KEEPER")
                            fail(at, "PULL_MODE is UP, DOWN, NONE or KEEPER: " + std::string{mode});
                        known->pull = mode == "UP" ? Constraint::Pull::Up : mode == "DOWN" ? Constraint::Pull::Down : Constraint::Pull::None;
                    }
            }
        }
        // A port that has attributes and no place is not placed: it says nothing here.
        std::erase_if(result.pins, [](const Constraint& constraint) { return constraint.pin.empty(); });
        return result;
    } catch (const DescriptionError& error) {
        return std::unexpected{error};
    }
}

}  // namespace siliconforge::fpga
