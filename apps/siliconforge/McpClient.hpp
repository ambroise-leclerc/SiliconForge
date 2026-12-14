#pragma once

#include "LocalHttp.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>

/// The few requests SiliconForge itself makes to the MCP of a window (WebFront's, revision 2025-11-25 over Streamable
/// HTTP): a session opened by `initialize`, its requests, and its end. A window keeps a bounded number of sessions, so
/// a session ends itself not to push out the one of an agent.
namespace siliconforge::app::mcpclient {

inline constexpr std::string_view protocolVersion = "2025-11-25";

/// How long the answer to a request is waited for: longer than the window gives a call (applicationmcp::callTimeout), so
/// that a long scenario is answered by the window and not given up here.
inline constexpr std::chrono::seconds answerTimeout = std::chrono::minutes{11};

class Session {
public:
    Session(Session&& other) noexcept : url(std::move(other.url)), token(std::move(other.token)), id(std::exchange(other.id, {})), last(other.last) {}
    Session& operator=(Session&&)      = delete;
    Session(const Session&)            = delete;
    Session& operator=(const Session&) = delete;
    ~Session() {
        if (!id.empty())
            (void)localhttp::post(url, token, {}, headers(), "DELETE");
    }

    /// Opens a session, or says why the server did not. `named` are further header lines of initialize, each ended by CR LF.
    [[nodiscard]] static std::expected<Session, std::string> open(localhttp::Url url, std::string token, std::string_view named = {}) {
        const nlohmann::json initialize{{"jsonrpc", "2.0"},
                                        {"id", 1},
                                        {"method", "initialize"},
                                        {"params",
                                         {{"protocolVersion", protocolVersion},
                                          {"capabilities", nlohmann::json::object()},
                                          {"clientInfo", {{"name", "siliconforge"}, {"version", "1"}}}}}};
        const auto answer = localhttp::post(url, token, initialize.dump(), named);
        if (!answer)
            return std::unexpected(answer.error());
        auto id = answer->header("Mcp-Session-Id");
        if (answer->status != 200 || id.empty())
            return std::unexpected(std::format("HTTP {}", answer->status));
        Session session{std::move(url), std::move(token), std::move(id)};
        const auto ready = localhttp::post(session.url, session.token, R"({"jsonrpc":"2.0","method":"notifications/initialized"})", session.headers());
        if (!ready)
            return std::unexpected(ready.error());
        if (ready->status != 200 && ready->status != 202)
            return std::unexpected(std::format("HTTP {} to notifications/initialized", ready->status));
        return session;
    }

    /// The `result` of a request, or why there is none.
    [[nodiscard]] std::expected<nlohmann::json, std::string> request(std::string_view method, const nlohmann::json& params = nlohmann::json::object()) {
        const nlohmann::json message{{"jsonrpc", "2.0"}, {"id", ++last}, {"method", method}, {"params", params}};
        const auto           answer = localhttp::post(url, token, message.dump(), headers(), "POST", answerTimeout);
        if (!answer)
            return std::unexpected(answer.error());
        auto parsed = nlohmann::json::parse(answer->body, nullptr, false);
        if (answer->status != 200 || !parsed.is_object() || !parsed.contains("result"))
            return std::unexpected(std::format("HTTP {}: {}", answer->status, answer->body));
        return std::move(parsed["result"]);
    }

    /// The identifier of the next request(), for notifications/cancelled.
    [[nodiscard]] int nextRequest() const { return last + 1; }

    /// A notification: nothing is answered.
    void notify(std::string_view method, const nlohmann::json& params) {
        (void)localhttp::post(url, token, nlohmann::json{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}}.dump(), headers());
    }

private:
    Session(localhttp::Url where, std::string secret, std::string session) : url(std::move(where)), token(std::move(secret)), id(std::move(session)) {}

    [[nodiscard]] std::string headers() const {
        return std::format("Mcp-Session-Id: {}\r\nMCP-Protocol-Version: {}\r\n", id, protocolVersion);
    }

    localhttp::Url url;
    std::string    token;
    std::string    id;
    int            last{1};
};

}  // namespace siliconforge::app::mcpclient
