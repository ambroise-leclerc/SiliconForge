#pragma once

#include "LocalHttp.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <optional>
#include <string>
#include <string_view>

/// The guard against a second window (#169): started from the terminal of a window, `siliconforge` would open another
/// one where the person expects the firmware in the one they watch.
namespace siliconforge::app::openwindow {

/// A window serves its tools on the loopback interface only: the token goes nowhere else.
[[nodiscard]] inline bool isLoopbackHost(std::string_view host) {
    if (host == "localhost" || host == "::1")
        return true;
    // 127.x.y.z, each part a byte: anything else that looks like it would be resolved as a name.
    if (!host.starts_with("127."))
        return false;
    auto rest = host.substr(4);
    for (int part = 0; part < 3; ++part) {
        unsigned   value  = 0;
        const auto parsed = std::from_chars(rest.data(), rest.data() + rest.size(), value);
        const auto length = static_cast<std::size_t>(parsed.ptr - rest.data());
        if (parsed.ec != std::errc{} || length > 3 || value > 255)
            return false;
        rest.remove_prefix(length);
        if (part < 2) {
            if (!rest.starts_with('.'))
                return false;
            rest.remove_prefix(1);
        }
    }
    return rest.empty();
}

/// Whether `body` is the result of the ping: HTTP 200 also carries the errors of JSON-RPC.
[[nodiscard]] inline bool isPong(std::string_view body) {
    const auto parsed = nlohmann::json::parse(body, nullptr, false);
    return parsed.is_object() && parsed.contains("result") && !parsed.contains("error") && parsed.value("jsonrpc", nlohmann::json{}) == "2.0";
}

/// Whether the MCP server at `url`, on this machine, answers a ping with `token`.
[[nodiscard]] inline bool answers(std::string_view url, std::string_view token) {
    const auto parsed = localhttp::parse(url);
    if (!parsed || !isLoopbackHost(parsed->host))
        return false;
    const auto answer = localhttp::post(*parsed, token, R"({"jsonrpc":"2.0","id":1,"method":"ping"})");
    return answer && answer->status == 200 && isPong(answer->body);
}

/// The address of the MCP server of the window whose terminal this process was started from, from the values of
/// `SILICONFORGE_MCP_URL` and `SILICONFORGE_MCP_TOKEN` (null when unset), when that window still answers: a window
/// closed since does not hold anything back.
template <typename Answers>
[[nodiscard]] std::optional<std::string> ofTerminal(const char* url, const char* token, Answers&& ping) {
    if (!url || !*url || !token || !*token || !ping(std::string_view{url}, std::string_view{token}))
        return std::nullopt;
    return std::string{url};
}

}  // namespace siliconforge::app::openwindow
