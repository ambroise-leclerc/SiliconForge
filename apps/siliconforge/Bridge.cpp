#include "Bridge.hpp"

#include "WebBridge.hpp"

#include <utility>

namespace siliconforge::app {

struct Bridge::Made {
    template <typename... Arguments>
    explicit Made(Arguments&&... arguments) : bridge(std::forward<Arguments>(arguments)...) { }

    WebBridge<Host> bridge;
};

Bridge::Bridge(Host& host, Simulation& simulation, std::string firmware, std::optional<std::string_view> catalogName, nlohmann::json circuit,
               std::string circuitLabel, std::filesystem::path directory, Capabilities allowed, std::uint16_t mcpPort)
    : made(std::make_unique<Made>(host, simulation, std::move(firmware), catalogName, std::move(circuit), std::move(circuitLabel), std::move(directory),
                                  std::move(allowed), mcpPort)) { }

Bridge::~Bridge() = default;

void Bridge::keepSources(std::string mcuDescription, std::vector<std::uint8_t> firmware) {
    made->bridge.keepSources(std::move(mcuDescription), std::move(firmware));
}
void Bridge::restore(const nlohmann::json& components, nlohmann::json page, std::vector<std::string> warnings, std::string origin) {
    made->bridge.restore(components, std::move(page), std::move(warnings), std::move(origin));
}
void Bridge::restoreDocument(const session::SavedCircuit& saved) {
    made->bridge.restoreDocument(saved);
}
void Bridge::persist(std::filesystem::path directory, std::string created) {
    made->bridge.persist(std::move(directory), std::move(created));
}
void Bridge::adopt(Host::UI ui) {
    made->bridge.adopt(std::move(ui));
}
const std::vector<mcp::Tool>& Bridge::agentTools() {
    return made->bridge.agentTools();
}
void Bridge::letAgentDrive(bool drives) {
    made->bridge.letAgentDrive(drives);
}
const webfront::mcp::Service* Bridge::applicationMcp() const {
    return made->bridge.applicationMcp();
}
std::optional<std::string> Bridge::agentUrl() const {
    return made->bridge.agentUrl();
}
std::map<std::string, unsigned> Bridge::joinedClients() {
    return made->bridge.joinedClients();
}
void Bridge::observeAgent(std::function<void(const mcp::Activity&)> observer) {
    made->bridge.observeAgent(std::move(observer));
}

}  // namespace siliconforge::app
