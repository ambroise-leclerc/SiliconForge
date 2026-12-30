#pragma once

// What the bridge asks of the application it serves, without the type of that application (#393).
//
// WebFront's application is a class template (its network, its files, its window), and so is each space of it. A bridge
// written against it is compiled again for each of them: the window, the server, the sessions of the service. Compiling
// the application took 8 GB for that. The bridge is compiled once, against Host (Bridge.cpp); what depends on the type
// of the application is the small part of HostOf.hpp.

#include "ApplicationMcp.hpp"

#include <webfront/Bridge.hpp>
#include <webfront/WebFront.hpp>
#include <webfront/components/pty/Options.hpp>

#include <exec/static_thread_pool.hpp>

#include <any>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <source_location>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace siliconforge::app {

namespace host {

template <typename... Signature>
struct SignatureList {};

/// The signatures of the functions the bridge registers on a space of the application (a session of the service), where
/// WebFront has no registration without the type of the application yet (BareNative/WebFront#1358): one registration
/// is compiled for each of these and each kind of space, not for each function. A function of another signature does not
/// compile (Host::cppFunction): add its signature here.
using Signatures = SignatureList<
    void(), std::string(), std::vector<std::string>(), std::vector<double>(),
    void(std::string), void(const std::string&), void(double), void(bool), std::string(std::string), std::string(std::vector<double>),
    void(std::string, std::string), void(std::string, std::vector<std::uint8_t>), void(double, std::string), bool(std::string, int),
    bool(std::string, double), std::string(std::string, double), std::string(std::string, std::string),
    std::tuple<double, double, double, double, std::vector<double>, std::vector<std::uint16_t>, std::vector<float>, std::vector<std::uint8_t>>(double, double),
    void(std::string, std::string, std::string), void(std::string, std::string, double), std::string(std::string, std::string, std::string),
    std::vector<std::uint8_t>(std::string, double, double),
    void(webfront::BridgeUI, std::string, std::string)>;

template <typename Function>
struct Unlisted;  // Never defined

template <typename Function, typename List>
inline constexpr bool listed = false;
template <typename Function, typename... Signature>
inline constexpr bool listed<Function, SignatureList<Signature...>> = (std::is_same_v<Function, std::function<Signature>> || ...);

}  // namespace host

class Host {
public:
    using UI        = webfront::BridgeUI;  ///< A page, without the type of the application.
    using Scheduler = decltype(std::declval<exec::static_thread_pool&>().get_scheduler());
    using Work      = std::function<std::string(std::string)>;

    /// The application or the space, behind its type: implemented where that type is known (HostOf.hpp).
    class Application {
    public:
        Application()                              = default;
        Application(const Application&)            = delete;
        Application& operator=(const Application&) = delete;
        virtual ~Application()                     = default;

        /// Where functions are registered without the type of the application, null for a space (see host::Signatures).
        [[nodiscard]] virtual webfront::BridgeFunctions* functions() = 0;
        /// A function of a space: `function` holds a std::function of one of host::Signatures.
        virtual bool add(std::string name, std::any function, std::source_location location) = 0;
        /// A function whose `work` runs on `worker`, and whose answer leaves from the server context.
        virtual bool addOnWorker(std::string name, Scheduler worker, Work work, std::source_location location) = 0;

        virtual void                                                   onUIStarted(std::function<void(UI)> handler)       = 0;
        [[nodiscard]] virtual webfront::UISubscription                 subscribeUIClosed(std::function<void(UI)> handler) = 0;
        [[nodiscard]] virtual std::size_t                              pendingWrites(const UI& ui) const                  = 0;
        [[nodiscard]] virtual webfront::http::RouteTable::Registration addRoute(std::string prefix, webfront::http::RouteHandler handler) = 0;

        [[nodiscard]] virtual bool allowsPtyPages() const                                      = 0;
        virtual void               registerPtyPage(webfront::PtyOptions options, std::string name) = 0;
        /// applicationmcp::serve on the application; never asked of one that allows no PTY page.
        [[nodiscard]] virtual std::unique_ptr<webfront::mcp::Service> serveMcp(std::vector<mcp::Tool> tools, Scheduler workers, Scheduler bench,
                                                                               applicationmcp::Settings settings, std::shared_ptr<applicationmcp::Gate> gate,
                                                                               std::function<void(const mcp::Activity&)> push) = 0;
    };

    /// `application` lives as long as the host, which must not outlive the application it stands for.
    explicit Host(Application& application) : application(application) { }
    Host(const Host&)            = delete;
    Host& operator=(const Host&) = delete;

    /// As the cppFunction of WebFront's application, for a callback that answers at once.
    template <typename Function>
    bool cppFunction(std::string name, Function&& function, std::source_location location = std::source_location::current()) {
        if (auto* functions = application.functions())
            return functions->cppFunction(std::move(name), std::forward<Function>(function), location);
        std::function typed{std::forward<Function>(function)};
        if constexpr (!host::listed<decltype(typed), host::Signatures>)
            host::Unlisted<decltype(typed)>{};  // The error names the signature to add to host::Signatures
        return application.add(std::move(name), std::any{std::move(typed)}, location);
    }
    bool cppFunctionOnWorker(std::string name, Scheduler worker, Work work, std::source_location location = std::source_location::current()) {
        return application.addOnWorker(std::move(name), worker, std::move(work), location);
    }

    void onUIStarted(std::function<void(UI)> handler) { application.onUIStarted(std::move(handler)); }
    [[nodiscard]] webfront::UISubscription subscribeUIClosed(std::function<void(UI)> handler) { return application.subscribeUIClosed(std::move(handler)); }
    /// Frames queued for the page and not written to the network yet.
    [[nodiscard]] std::size_t pendingWrites(const UI& ui) const { return application.pendingWrites(ui); }
    [[nodiscard]] webfront::http::RouteTable::Registration addRoute(std::string prefix, webfront::http::RouteHandler handler) {
        return application.addRoute(std::move(prefix), std::move(handler));
    }
    [[nodiscard]] bool allowsPtyPages() const { return application.allowsPtyPages(); }
    void               registerPtyPage(webfront::PtyOptions options, std::string name) { application.registerPtyPage(std::move(options), std::move(name)); }
    [[nodiscard]] std::unique_ptr<webfront::mcp::Service> serveMcp(std::vector<mcp::Tool> tools, Scheduler workers, Scheduler bench, applicationmcp::Settings settings,
                                                                   std::shared_ptr<applicationmcp::Gate> gate, std::function<void(const mcp::Activity&)> push) {
        return application.serveMcp(std::move(tools), workers, bench, std::move(settings), std::move(gate), std::move(push));
    }

private:
    Application& application;
};

namespace applicationmcp {

/// The tools on the MCP of the application a host stands for.
[[nodiscard]] inline std::unique_ptr<webfront::mcp::Service> serve(Host& host, std::vector<mcp::Tool> tools, Host::Scheduler workers, Host::Scheduler bench,
                                                                   Settings settings, std::shared_ptr<Gate> gate, std::function<void(const mcp::Activity&)> push) {
    return host.serveMcp(std::move(tools), workers, bench, std::move(settings), std::move(gate), std::move(push));
}

}  // namespace applicationmcp

}  // namespace siliconforge::app
