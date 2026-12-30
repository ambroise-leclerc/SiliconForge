#pragma once

// The bridge of one emulation, compiled once (#393): WebBridge (WebBridge.hpp) on a Host (Host.hpp), behind a class that
// names neither. The application and the sessions of the service include this header and HostOf.hpp, not WebBridge.hpp,
// which only Bridge.cpp and the tests of the bridge compile.

#include "Capabilities.hpp"
#include "Host.hpp"
#include "SessionState.hpp"
#include "Simulation.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::app {

class Bridge {
public:
    /// As WebBridge: `host` stands for the application, which serves once the bridge is made. See WebBridge::WebBridge.
    Bridge(Host& host, Simulation& simulation, std::string firmware, std::optional<std::string_view> catalogName = std::nullopt,
           nlohmann::json circuit = nullptr, std::string circuitLabel = {}, std::filesystem::path directory = {},
           Capabilities allowed = Capabilities::workstation(), std::uint16_t mcpPort = 0);
    Bridge(const Bridge&)            = delete;
    Bridge& operator=(const Bridge&) = delete;
    ~Bridge();

    // Each as the function of WebBridge of the same name.
    void keepSources(std::string mcuDescription, std::vector<std::uint8_t> firmware);
    void restore(const nlohmann::json& components, nlohmann::json page, std::vector<std::string> warnings, std::string origin);
    void restoreDocument(const session::SavedCircuit& saved);
    void persist(std::filesystem::path directory, std::string created);
    void adopt(Host::UI ui);
    const std::vector<mcp::Tool>& agentTools();
    void letAgentDrive(bool drives);
    [[nodiscard]] const webfront::mcp::Service*      applicationMcp() const;
    [[nodiscard]] std::optional<std::string>         agentUrl() const;
    [[nodiscard]] std::map<std::string, unsigned>    joinedClients();
    void observeAgent(std::function<void(const mcp::Activity&)> observer);

private:
    struct Made;  // WebBridge<Host>
    std::unique_ptr<Made> made;
};

}  // namespace siliconforge::app
