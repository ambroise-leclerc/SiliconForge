// The interface in the native window: the unit that instantiates WebFront's application with its window (Launch.hpp).
// In a build without an engine for it, nothing of that application is instantiated.

#include "Serving.hpp"

#include <memory>
#include <stdexcept>
#include <utility>

namespace siliconforge::app::launch {

namespace {

using WindowApp = webfront::BasicWFWithFrontend<webfront::NetProvider, Filesystem, webfront::detail::EmbeddedFrontendType>;

template <typename App>
class Opened final : public Window {
public:
    explicit Opened(const Options& options) : web(webConfig(options)) { }

    int serve(Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
              const std::filesystem::path& workspace) override {
        return launch::serve(web, simulation, options, firmwareName, std::move(circuit), workspace, true);
    }

private:
    App web;
};

template <typename App>
int sessionsIn(const Options& options, session::Store& store, SessionStart start) {
    App window{webConfig(options)};
    return serveSessions(window, store, std::move(start), options);
}

}  // namespace

bool hasWindowEngine() {
    return webfront::embeddedFrontendAvailable;
}

std::unique_ptr<Window> openWindow([[maybe_unused]] const Options& options) {
    if constexpr (webfront::embeddedFrontendAvailable)
        return std::make_unique<Opened<WindowApp>>(options);
    else
        throw std::runtime_error("this build has no native window engine");
}

int serveSessionsInWindow([[maybe_unused]] const Options& options, [[maybe_unused]] session::Store& store, [[maybe_unused]] SessionStart start) {
    if constexpr (webfront::embeddedFrontendAvailable)
        return sessionsIn<WindowApp>(options, store, std::move(start));
    else
        throw std::runtime_error("this build has no native window engine");
}

}  // namespace siliconforge::app::launch
