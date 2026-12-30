// The interface served to a browser: the unit that instantiates WebFront's application without a window (Launch.hpp).

#include "Serving.hpp"

#include <utility>

namespace siliconforge::app::launch {

namespace {
using ServedApp = webfront::BasicWF<webfront::NetProvider, Filesystem>;
}

int serveInBrowser(Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
                   const std::filesystem::path& workspace) {
    ServedApp web{webConfig(options)};
    return serve(web, simulation, options, firmwareName, std::move(circuit), workspace, false);
}

int serveSessionsInBrowser(const Options& options, session::Store& store, SessionStart start) {
    ServedApp web{webConfig(options)};
    return serveSessions(web, store, std::move(start), options);
}

}  // namespace siliconforge::app::launch
