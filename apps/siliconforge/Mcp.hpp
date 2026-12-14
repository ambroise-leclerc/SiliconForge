#pragma once

#include <nlohmann/json.hpp>

#include <webfront/http/HTTPServer.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// The MCP server of the window (ADR 0011, #76): the agent client launched in the terminal acts on the emulation the
/// person sees, through tools, and each call shows in the window. The protocol is JSON-RPC 2.0 over the Streamable HTTP
/// transport of MCP, reduced to what a tool server needs: POST answered with application/json, no event stream.
namespace siliconforge::app::mcp {

/// The newest revision of the protocol this server speaks; an older one a client asks for is answered in its own terms.
inline constexpr std::string_view latestVersion = "2025-06-18";
inline constexpr std::array<std::string_view, 3> versions{latestVersion, "2025-03-26", "2024-11-05"};

/// A tool that could not act on its arguments: the agent reads the message as the result of its call (isError), and
/// the protocol goes on.
struct ToolError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Tool {
    std::string    name;
    std::string    title;
    std::string    description;
    nlohmann::json inputSchema;
    /// The tool changes the emulation shown in the window: refused while the person keeps the controls.
    bool           changesEmulation{false};
    std::function<nlohmann::json(const nlohmann::json& arguments)> call{};
    /// In place of `call`, for a tool that waits (for the emulation, a scenario): it may block its thread for seconds, and
    /// gives up when `stopped` says so.
    std::function<nlohmann::json(const nlohmann::json& arguments, const std::function<bool()>& stopped)> wait{};
    /// The change a tool that only reads may also be asked to make, after `wait` or `call`, when `writesAllowed` says so
    /// (the load of bench_run). Such a tool stays callable while the person keeps the controls.
    std::function<nlohmann::json(const nlohmann::json& arguments, nlohmann::json result, bool writesAllowed)> finish{};
    /// `wait` runs scenarios: on the worker of the bench, one at a time, and a run queued there holds no other tool.
    bool onBench{false};
};

/// The refusal of a tool that changes the emulation while the person keeps the controls.
inline constexpr std::string_view controlsKept = "The person keeps the controls of the window: the tools that change the emulation are off "
                                                 "(\"Let the agent drive\" in the window). Read-only tools still answer.";

/// One call of a tool, as the window's journal shows it.
struct Activity {
    std::string    tool;
    nlohmann::json arguments;
    bool           ok{true};
    std::string    summary;  ///< The result or the error, shortened.
    nlohmann::json result;   ///< What the tool returned (null on an error).
};

/// A result or an error as the journal shows it: at most 300 bytes, not cut in the middle of a UTF-8 sequence.
[[nodiscard]] inline std::string shorten(std::string text) {
    constexpr std::size_t limit = 300;
    if (text.size() > limit) {
        text.resize(limit);
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
            text.pop_back();
        text += "…";
    }
    return text;
}

/// The entry of the journal for a tool that answered `value`.
[[nodiscard]] inline Activity answered(std::string tool, nlohmann::json arguments, const nlohmann::json& value) {
    auto summary = shorten(value.is_string() ? value.get<std::string>()
                                             : value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    return {.tool = std::move(tool), .arguments = std::move(arguments), .ok = true, .summary = std::move(summary), .result = value};
}

/// The text of a result, as the model reads it. It may hold bytes that are not UTF-8 (the serial output of a firmware):
/// they are replaced.
[[nodiscard]] inline std::string resultText(const nlohmann::json& value) {
    return value.is_string() ? value.get<std::string>() : value.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// JSON-RPC error codes.
namespace rpc {
inline constexpr int parseError     = -32700;
inline constexpr int invalidRequest = -32600;
inline constexpr int methodNotFound = -32601;
inline constexpr int invalidParams  = -32602;
inline constexpr int internalError  = -32603;
}  // namespace rpc

/// The arguments of a tool, read with the message the agent needs to fix its call.
inline const nlohmann::json& argument(const nlohmann::json& arguments, std::string_view name, nlohmann::json::value_t type) {
    const auto found = arguments.find(name);
    const auto fits  = found != arguments.end() &&
                      (found->type() == type || (type == nlohmann::json::value_t::number_float && found->is_number()));
    if (!fits)
        throw ToolError{std::format("The argument {} is missing or is not a {}", name,
                                    type == nlohmann::json::value_t::string ? "string" : type == nlohmann::json::value_t::boolean ? "boolean" : "number")};
    return *found;
}
inline std::string text(const nlohmann::json& arguments, std::string_view name) {
    return argument(arguments, name, nlohmann::json::value_t::string).get<std::string>();
}
inline double number(const nlohmann::json& arguments, std::string_view name) {
    return argument(arguments, name, nlohmann::json::value_t::number_float).get<double>();
}
/// An optional boolean argument, checked before the tool acts: a wrong type must not leave half of it done.
inline bool flag(const nlohmann::json& arguments, std::string_view name, bool absent) {
    return arguments.contains(name) ? argument(arguments, name, nlohmann::json::value_t::boolean).get<bool>() : absent;
}
/// An optional count (an integer of 0 or more).
inline std::size_t count(const nlohmann::json& arguments, std::string_view name, std::size_t absent) {
    const auto found = arguments.find(name);
    if (found == arguments.end())
        return absent;
    if (!found->is_number_unsigned() && !(found->is_number_integer() && found->get<std::int64_t>() >= 0))
        throw ToolError{std::format("The argument {} is an integer of 0 or more", name)};
    return found->get<std::size_t>();
}

/// The tools and the protocol, independent of the transport.
class Server {
public:
    explicit Server(std::string serverInstructions, std::string serverVersion = "1")
        : instructions(std::move(serverInstructions)), version(std::move(serverVersion)) {}

    void add(Tool tool) {
        std::scoped_lock lock{mutex};
        tools.push_back(std::move(tool));
    }

    /// While it returns false, the tools that change the emulation are refused: the person keeps the controls.
    std::function<bool()> allowsChanges = [] { return true; };
    /// Called after each tools/call, from the thread of the call.
    std::function<void(const Activity&)> onActivity;

    /// The tools, in the order they were added: what the MCP of the application declares too (ApplicationMcp.hpp).
    [[nodiscard]] std::vector<Tool> all() {
        std::scoped_lock lock{mutex};
        return tools;
    }

    /// Answers one JSON-RPC message, or a batch of them: a request gets its response, a notification nothing.
    [[nodiscard]] std::optional<nlohmann::json> handle(const nlohmann::json& message) {
        if (message.is_array()) {
            if (message.empty())
                return failure(nullptr, rpc::invalidRequest, "Empty batch");
            auto answers = nlohmann::json::array();
            for (const auto& entry : message)
                if (auto answer = handleOne(entry))
                    answers.push_back(std::move(*answer));
            return answers.empty() ? std::nullopt : std::optional{std::move(answers)};
        }
        return handleOne(message);
    }

    /// The same for the text of an HTTP body; text that is not JSON gets a parse error.
    [[nodiscard]] std::optional<std::string> handleText(std::string_view body) {
        nlohmann::json message;
        try {
            message = nlohmann::json::parse(body);
        } catch (const nlohmann::json::exception&) {
            return dump(failure(nullptr, rpc::parseError, "The body is not JSON"));
        }
        auto answer = handle(message);
        return answer ? std::optional{dump(*answer)} : std::nullopt;
    }

    [[nodiscard]] static std::string dump(const nlohmann::json& value) {
        return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

private:
    static nlohmann::json failure(const nlohmann::json& id, int code, std::string message) {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", std::move(message)}}}};
    }
    static nlohmann::json success(const nlohmann::json& id, nlohmann::json result) {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
    }

    /// The id of a message, when it is one JSON-RPC allows (a string, a number or null): what an error answers to.
    static nlohmann::json idOf(const nlohmann::json& message) {
        if (!message.is_object())
            return nullptr;
        const auto found = message.find("id");
        return found != message.end() && (found->is_string() || found->is_number() || found->is_null()) ? *found : nlohmann::json{};
    }

    /// Every element of a batch gets its answer: whatever an element holds, nothing it does escapes as an exception.
    std::optional<nlohmann::json> handleOne(const nlohmann::json& message) {
        try {
            return dispatch(message);
        } catch (const std::exception&) {
            return failure(idOf(message), rpc::internalError, "The request could not be handled");
        }
    }

    std::optional<nlohmann::json> dispatch(const nlohmann::json& message) {
        const auto field = [&](std::string_view name) {
            const auto found = message.find(name);
            return found == message.end() ? nullptr : &*found;
        };
        if (!message.is_object())
            return failure(nullptr, rpc::invalidRequest, "Not a JSON-RPC 2.0 request");
        const auto* rpcVersion = field("jsonrpc");
        const auto* name    = field("method");
        if (!rpcVersion || !rpcVersion->is_string() || *rpcVersion != "2.0" || !name || !name->is_string()) {
            if (!name && (field("result") || field("error")))
                return std::nullopt;  // A response to a request of ours: there are none, nothing to answer.
            return failure(idOf(message), rpc::invalidRequest, "Not a JSON-RPC 2.0 request");
        }
        const auto  method = name->get<std::string>();
        const auto* id     = field("id");
        if (!id)
            return std::nullopt;  // A notification (notifications/initialized, notifications/cancelled...): no answer.
        if (!id->is_string() && !id->is_number() && !id->is_null())
            return failure(nullptr, rpc::invalidRequest, "The id of a request is a string or a number");
        const auto* given  = field("params");
        if (given && !given->is_object())
            return failure(*id, rpc::invalidParams, "The params of " + method + " are an object");
        const auto params = given ? *given : nlohmann::json::object();
        if (method == "initialize")
            return success(*id, initialize(params));
        if (method == "ping")
            return success(*id, nlohmann::json::object());
        if (method == "tools/list")
            return success(*id, {{"tools", list()}});
        if (method == "tools/call") {
            if (!params.contains("name") || !params.at("name").is_string())
                return failure(*id, rpc::invalidParams, "tools/call needs the name of a tool");
            const auto arguments = params.contains("arguments") ? params.at("arguments") : nlohmann::json::object();
            if (!arguments.is_object())
                return failure(*id, rpc::invalidParams, "The arguments of a tool are an object");
            auto tool = find(params.at("name").get<std::string>());
            if (!tool)
                return failure(*id, rpc::invalidParams, "Unknown tool: " + params.at("name").get<std::string>());
            return success(*id, call(*tool, arguments));
        }
        return failure(*id, rpc::methodNotFound, "Unknown method: " + method);
    }

    nlohmann::json initialize(const nlohmann::json& params) const {
        const auto found  = params.find("protocolVersion");
        const auto asked  = found != params.end() && found->is_string() ? found->get<std::string>() : std::string{};
        const auto agreed = std::ranges::find(versions, asked) != versions.end() ? asked : std::string{latestVersion};
        return {{"protocolVersion", agreed},
                {"capabilities", {{"tools", {{"listChanged", false}}}}},
                {"serverInfo", {{"name", "siliconforge"}, {"title", "SiliconForge"}, {"version", version}}},
                {"instructions", instructions}};
    }

    nlohmann::json list() {
        std::scoped_lock lock{mutex};
        auto             listed = nlohmann::json::array();
        for (const auto& tool : tools)
            listed.push_back({{"name", tool.name},
                              {"title", tool.title},
                              {"description", tool.description},
                              {"inputSchema", tool.inputSchema},
                              {"annotations", {{"readOnlyHint", !tool.changesEmulation}, {"openWorldHint", false}}}});
        return listed;
    }

    std::optional<Tool> find(const std::string& name) {
        std::scoped_lock lock{mutex};
        const auto found = std::ranges::find(tools, name, &Tool::name);
        return found == tools.end() ? std::nullopt : std::optional{*found};
    }

    nlohmann::json call(const Tool& tool, const nlohmann::json& arguments) {
        Activity       activity;
        nlohmann::json result;
        try {
            if (tool.changesEmulation && !allowsChanges())
                throw ToolError{std::string{controlsKept}};
            auto value = tool.wait ? tool.wait(arguments, [] { return false; }) : tool.call(arguments);
            if (tool.finish)
                value = tool.finish(arguments, std::move(value), allowsChanges());
            activity = answered(tool.name, arguments, value);
            result   = {{"content", nlohmann::json::array({{{"type", "text"}, {"text", resultText(value)}}})},
                        {"isError", false}};
            if (value.is_object())
                result["structuredContent"] = value;
        } catch (const std::exception& error) {  // A ToolError, or a failure of the emulation the agent should know of.
            activity = {.tool = tool.name, .arguments = arguments, .ok = false, .summary = shorten(error.what()), .result = nullptr};
            result   = {{"content", nlohmann::json::array({{{"type", "text"}, {"text", error.what()}}})}, {"isError", true}};
        }
        if (onActivity)
            onActivity(activity);
        return result;
    }

    std::string       instructions;
    std::string       version;
    std::mutex        mutex;
    std::vector<Tool> tools;
};

/// Keep a complete UTF-8 character together when a bounded read cuts through it.
inline std::size_t serialChunkSize(std::string_view output, std::size_t start, std::size_t limit) {
    auto end = start + std::min(limit, output.size() - start);
    if (end == output.size()) return end - start;
    auto lead = end;
    while (lead > start && (static_cast<unsigned char>(output[lead]) & 0xc0) == 0x80) --lead;
    const auto byte = static_cast<unsigned char>(output[lead]);
    const std::size_t width = byte >= 0xc2 && byte <= 0xdf ? 2 : byte >= 0xe0 && byte <= 0xef ? 3 : byte >= 0xf0 && byte <= 0xf4 ? 4 : 1;
    if (lead < end && lead + width > end && lead + width <= output.size()) {
        bool continuation = true;
        for (auto i = lead + 1; i < lead + width; ++i)
            continuation &= (static_cast<unsigned char>(output[i]) & 0xc0) == 0x80;
        if (continuation) end = lead;
    }
    return end - start;
}

/// A token of 128 random bits, in hexadecimal: what a client presents as `Authorization: Bearer <token>`.
[[nodiscard]] inline std::string newToken() {
    std::random_device device;
    std::string        token;
    for (int i = 0; i < 4; ++i)
        token += std::format("{:08x}", static_cast<std::uint32_t>(device()));
    return token;
}

/// Compares in a time that does not depend on where the two differ.
[[nodiscard]] inline bool sameToken(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    unsigned char difference = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    return difference == 0;
}

/// A request without `Origin` comes from a program (the client); a page may only be of a loopback origin. This stops a
/// web page the user opens elsewhere from reaching the server through a name rebound to 127.0.0.1 (DNS rebinding).
[[nodiscard]] inline bool trustedOrigin(const std::optional<std::string>& origin) {
    if (!origin)
        return true;
    std::string lowered;
    for (const char c : *origin)
        lowered += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (std::string_view scheme : {"http://", "https://"}) {
        if (!lowered.starts_with(scheme))
            continue;
        auto host = std::string_view{lowered}.substr(scheme.size());
        if (host.starts_with("[::1]"))
            host.remove_prefix(5);
        else if (host.starts_with("localhost"))
            host.remove_prefix(9);
        else if (host.starts_with("127.")) {
            host.remove_prefix(4);
            while (!host.empty() && (std::isdigit(static_cast<unsigned char>(host.front())) || host.front() == '.'))
                host.remove_prefix(1);
        } else
            return false;
        return host.empty() || (host.front() == ':' && host.size() > 1 &&
                                std::ranges::all_of(host.substr(1), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }));
    }
    return false;
}

/// Whether `body` is the request by which a client connects: what makes the window count it as joined. A notification,
/// an unknown method or text that is not JSON also gets an HTTP success or a JSON-RPC error, and says nothing of the kind.
[[nodiscard]] inline bool isInitialize(std::string_view body) {
    const auto message = nlohmann::json::parse(body, nullptr, false);
    return message.is_object() && message.contains("id") && message.value("jsonrpc", nlohmann::json{}) == "2.0" &&
           message.value("method", nlohmann::json{}) == "initialize" && (!message.contains("params") || message.at("params").is_object());
}

/// The HTTP route of the server: `POST <prefix>` with `Authorization: Bearer <token>`.
[[nodiscard]] inline webfront::http::RouteReply answer(Server& server, std::string_view token, const webfront::http::RouteRequest& request) {
    using webfront::http::Response;
    webfront::http::RouteReply reply;
    const auto                 respond = [&](Response::StatusCode status, std::string body, std::string type = "application/json") {
        reply.status  = status;
        reply.headers = {{"Content-Type", std::move(type)}, {"Cache-Control", "no-store"}};
        reply.contentLength = body.size();
        if (!body.empty())
            reply.body = [body = std::move(body), sent = std::size_t{0}](std::span<char> out) mutable {
                const auto count = std::min(out.size(), body.size() - sent);
                std::copy_n(body.data() + sent, count, out.data());
                sent += count;
                return count;
            };
        return reply;
    };
    const auto error = [&](Response::StatusCode status, std::string_view message) {
        return respond(status, Server::dump({{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", rpc::invalidRequest}, {"message", message}}}}));
    };
    if (!trustedOrigin(request.request.getHeaderValue("Origin")))
        return error(Response::forbidden, "This origin may not use the server");
    const auto authorization = request.request.getHeaderValue("Authorization").value_or("");
    constexpr std::string_view bearer = "Bearer ";
    const auto presented = authorization.size() > bearer.size() &&
                                   std::ranges::equal(std::string_view{authorization}.substr(0, bearer.size()), bearer,
                                                      [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); })
                               ? std::string_view{authorization}.substr(bearer.size())
                               : std::string_view{};
    if (!sameToken(presented, token)) {
        auto refused = error(Response::unauthorized, "Missing or wrong token");
        refused.headers.emplace_back("WWW-Authenticate", "Bearer");
        return refused;
    }
    if (request.request.method != webfront::http::Request::Method::Post) {
        auto refused = error(Response::methodNotAllowed, "This server answers POST only: there is no event stream");
        refused.headers.emplace_back("Allow", "POST");
        return refused;
    }
    auto answered = server.handleText(request.body);
    if (!answered)
        return respond(Response::accepted, {});  // Notifications and responses: accepted, nothing to say.
    return respond(Response::ok, std::move(*answered));
}

}  // namespace siliconforge::app::mcp
