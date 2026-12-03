// The confinement of the agent terminal alone (Confinement.hpp, #173), for its test: it needs neither the interface nor
// WebFront, so every platform of the CI builds and runs it.

#include "Confinement.hpp"

int main(int argc, char** argv) {
    return siliconforge::app::confinement::main(argc - 1, argv + 1);
}
