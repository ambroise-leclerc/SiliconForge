#pragma once

// The host of a bridge (Host.hpp) for one type of WebFront application, or for a space of one: the only part of the
// bridge that is compiled for each of them (#393).

#include "Host.hpp"

#include <webfront/PtyPage.hpp>
#include <webfront/WebFront.hpp>

#include <any>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <source_location>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace siliconforge::app {

namespace host {

/// A whole application, which has spaces; a space has none.
template <typename App>
concept Whole = requires { typename App::Space; };

}  // namespace host

/// The host of a bridge that serves `App`: `HostOf host{web}; Bridge bridge{host, ...};`. Made before the bridge and
/// destroyed after it; the application outlives both.
template <typename App>
class HostOf final : private Host::Application, public Host {
public:
    using Browser = typename App::UI;  ///< A page as the application knows it.

    explicit HostOf(App& served) : Host(static_cast<Host::Application&>(*this)), app(served) {
        if constexpr (host::Whole<App>)
            light.emplace(webfront::bridgeFunctions(app));
        // The pages as the application knows them, for what a page without that type cannot say (pendingWrites).
        started = app.subscribeUIStarted([this](Browser ui) { (void)browser(ui); });
        closed  = app.subscribeUIClosed([this](Browser ui) {
            std::scoped_lock lock{mutex};
            browsers.erase(ui.id());
        });
    }

    /// The page for the bridge. A page that connected before the host was made is known from here on.
    [[nodiscard]] Host::UI browser(const Browser& ui) {
        {
            std::scoped_lock lock{mutex};
            browsers.insert_or_assign(ui.id(), ui);
        }
        return webfront::bridgeUI(ui);
    }

private:
    [[nodiscard]] webfront::BridgeFunctions* functions() override { return light ? &*light : nullptr; }

    bool add([[maybe_unused]] std::string name, [[maybe_unused]] std::any function, [[maybe_unused]] std::source_location location) override {
        if constexpr (host::Whole<App>)
            throw std::logic_error("The functions of an application are registered through webfront::BridgeFunctions");
        else
            return addAmong(name, function, location, std::type_identity<host::Signatures>{});
    }

    template <typename... Signature>
    bool addAmong(std::string& name, std::any& function, const std::source_location& location, std::type_identity<host::SignatureList<Signature...>>) {
        bool added = false;
        if (!(addAs(std::type_identity<Signature>{}, name, function, location, added) || ...))
            throw std::logic_error("The signature of " + name + " is not one of host::Signatures");
        return added;
    }

    /// Registers `function` when it is a std::function of this signature. The page that calls is given as the bridge knows it.
    template <typename Result, typename... Arguments>
    bool addAs(std::type_identity<Result(Arguments...)>, std::string& name, std::any& function, const std::source_location& location, bool& added) {
        auto* typed = std::any_cast<std::function<Result(Arguments...)>>(&function);
        if (!typed)
            return false;
        added = app.cppFunction(std::move(name), std::move(*typed), location);
        return true;
    }
    template <typename Result, typename... Arguments>
    bool addAs(std::type_identity<Result(Host::UI, Arguments...)>, std::string& name, std::any& function, const std::source_location& location, bool& added) {
        auto* typed = std::any_cast<std::function<Result(Host::UI, Arguments...)>>(&function);
        if (!typed)
            return false;
        added = app.cppFunction(
            std::move(name),
            std::function<Result(Browser, Arguments...)>{[call = std::move(*typed)](Browser caller, Arguments... arguments) {
                return call(webfront::bridgeUI(caller), std::move(arguments)...);
            }},
            location);
        return true;
    }

    bool addOnWorker(std::string name, Host::Scheduler worker, Host::Work work, std::source_location location) override {
        return app.cppFunction(
            std::move(name),
            [worker, work = std::move(work)](std::string argument) {
                namespace ex = webfront::networking::ex;
                return ex::starts_on(worker, ex::just(std::move(argument)) | ex::then(work));
            },
            location);
    }

    void onUIStarted(std::function<void(Host::UI)> handler) override {
        app.onUIStarted([this, handler = std::move(handler)](Browser ui) { handler(browser(ui)); });
    }
    [[nodiscard]] webfront::UISubscription subscribeUIClosed(std::function<void(Host::UI)> handler) override {
        return app.subscribeUIClosed([handler = std::move(handler)](Browser ui) { handler(webfront::bridgeUI(ui)); });
    }
    [[nodiscard]] std::size_t pendingWrites(const Host::UI& ui) const override {
        std::optional<Browser> known;
        {
            std::scoped_lock lock{mutex};
            if (const auto found = browsers.find(ui.id()); found != browsers.end())
                known = found->second;
        }
        return known ? known->pendingWrites() : 0;
    }
    [[nodiscard]] webfront::http::RouteTable::Registration addRoute(std::string prefix, webfront::http::RouteHandler handler) override {
        return app.addRoute(std::move(prefix), std::move(handler));
    }

    [[nodiscard]] bool allowsPtyPages() const override {
        if constexpr (requires { app.allowsPtyPages(); app.mcpCatalog(); })
            return app.allowsPtyPages();
        else
            return false;
    }
    void registerPtyPage([[maybe_unused]] webfront::PtyOptions options, [[maybe_unused]] std::string name) override {
        if constexpr (requires { app.allowsPtyPages(); app.mcpCatalog(); })
            webfront::registerPtyPage(app, std::move(options), std::move(name));
        else
            throw std::logic_error("A space has no PTY page");
    }
    [[nodiscard]] std::unique_ptr<webfront::mcp::Service> serveMcp([[maybe_unused]] std::vector<mcp::Tool> tools, [[maybe_unused]] Host::Scheduler workers,
                                                                   [[maybe_unused]] Host::Scheduler bench, [[maybe_unused]] applicationmcp::Settings settings,
                                                                   [[maybe_unused]] std::shared_ptr<applicationmcp::Gate> gate,
                                                                   [[maybe_unused]] std::function<void(const mcp::Activity&)> push) override {
        if constexpr (requires { app.allowsPtyPages(); app.mcpCatalog(); })
            return applicationmcp::serve(app, std::move(tools), workers, bench, std::move(settings), std::move(gate), std::move(push));
        else
            throw std::logic_error("A space has no MCP of its own");
    }

    App&                                     app;
    std::optional<webfront::BridgeFunctions> light;
    mutable std::mutex                       mutex;
    std::map<std::size_t, Browser>           browsers;
    webfront::UISubscription                 started;
    webfront::UISubscription                 closed;
};

}  // namespace siliconforge::app
