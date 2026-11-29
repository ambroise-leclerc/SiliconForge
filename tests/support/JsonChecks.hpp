#pragma once

#include <nlohmann/json.hpp>
#include <webfront/testing/Bdd.hpp>

#include <source_location>
#include <string>
#include <type_traits>

// checkEqual() of webfront::bdd 1.3.0 compares two operands convertible to std::string_view as strings. With MSVC,
// nlohmann::json converts implicitly to std::string_view (GCC and Clang exclude that conversion), so checkEqual(json,
// "text") or checkEqual(json, json) read an object as a string and throw type_error.302. These overloads, more
// constrained than those of webfront::bdd, compare a JSON operand with == and write both operands as JSON. A test file
// that compares JSON values includes this header. To remove once ambroise-leclerc/WebFront#739 is fixed.

namespace siliconforge::test {

template <typename T>
concept Json = std::is_same_v<std::remove_cvref_t<T>, nlohmann::json> || std::is_same_v<std::remove_cvref_t<T>, nlohmann::ordered_json>;

template <typename T>
std::string jsonText(const T& value) {
    if constexpr (Json<T>)
        return value.dump();
    else if constexpr (requires { nlohmann::json(value); })
        return nlohmann::json(value).dump();
    else
        return "{?}";
}

/// The result of comparing a JSON operand, which explains its failure with both operands.
template <typename L, typename R>
struct JsonEquality {
    const L& left;
    const R& right;
    bool     equal;

    explicit operator bool() const { return equal; }
    std::string explain() const { return "left:  " + jsonText(left) + "\n  right: " + jsonText(right); }
};

}  // namespace siliconforge::test

template <typename L, typename R>
    requires(siliconforge::test::Json<L> || siliconforge::test::Json<R>)
bool checkEqual(const L& left, const R& right, std::source_location location = std::source_location::current()) {
    return webfront::bdd::check(siliconforge::test::JsonEquality<L, R>{left, right, static_cast<bool>(left == right)}, location);
}

template <typename L, typename R>
    requires(siliconforge::test::Json<L> || siliconforge::test::Json<R>)
void requireEqual(const L& left, const R& right, std::source_location location = std::source_location::current()) {
    webfront::bdd::require(siliconforge::test::JsonEquality<L, R>{left, right, static_cast<bool>(left == right)}, location);
}
