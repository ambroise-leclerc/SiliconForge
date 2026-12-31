# The tests are written with WebFront's BDD framework: one header, and a CMake function that registers each scenario in
# CTest. Without the application, only that part of WebFront is taken: its sources are downloaded, not configured.
if(NOT TARGET WebFront::Bdd)
    CPMAddPackage(NAME WebFront GITHUB_REPOSITORY ambroise-leclerc/WebFront GIT_TAG ${SILICONFORGE_WEBFRONT_TAG} DOWNLOAD_ONLY YES)
    include(${WebFront_SOURCE_DIR}/cmake/WebFrontBddTarget.cmake)
endif()

# Firmware: compiled from firmware/src when avr-gcc is available, otherwise the committed firmware/prebuilt is used.
find_program(AVR_GCC avr-gcc)
find_program(AVR_OBJCOPY avr-objcopy)
find_program(AVR_OBJDUMP avr-objdump)
find_program(MAKE_PROGRAM NAMES make gmake)
if(AVR_GCC AND AVR_OBJCOPY AND MAKE_PROGRAM)
    set(SILICONFORGE_FIRMWARE_DIR ${PROJECT_BINARY_DIR}/firmware)
    add_custom_target(firmware ALL
        COMMAND ${MAKE_PROGRAM} -C ${PROJECT_SOURCE_DIR}/firmware BUILD=${SILICONFORGE_FIRMWARE_DIR}
        COMMENT "Building the firmware with avr-gcc"
        VERBATIM)
    set(SILICONFORGE_FIRMWARE_FROM_SOURCE 1)
else()
    set(SILICONFORGE_FIRMWARE_DIR ${PROJECT_SOURCE_DIR}/firmware/prebuilt)
    message(STATUS "avr-gcc, avr-objcopy or make not found: the tests use the committed firmware/prebuilt binaries "
                   "(install gcc-avr, avr-libc and binutils-avr to build firmware/src)")
endif()

add_executable(siliconforge_tests
    support/Main.cpp
    support/PublicHeaders.cpp
    unit/DescriptionTests.cpp
    unit/CircuitDescriptionTests.cpp
    unit/CircuitEditTests.cpp
    unit/CircuitDiagnosticsTests.cpp
    unit/ComponentBatchOneTests.cpp
    unit/ComponentBatchTwoTests.cpp
    unit/CircuitFileTests.cpp
    unit/CatalogTests.cpp
    unit/CircuitModelTests.cpp
    unit/DeviceTests.cpp
    unit/FpgaNetlistTests.cpp
    unit/FpgaDesignTests.cpp
    unit/FpgaDeviceTests.cpp
    unit/CircuitTransientTests.cpp
    unit/CircuitNonlinearTests.cpp
    unit/CircuitBoardTests.cpp
    unit/CircuitStandaloneTests.cpp
    unit/CircuitTangNanoTests.cpp
    unit/ProjectTests.cpp
    unit/BenchSupplyTests.cpp
    unit/GeneratorTests.cpp
    unit/TftTests.cpp
    unit/Hd44780Tests.cpp
    unit/PeripheralTests.cpp
    unit/CircuitPeripheralTests.cpp
    unit/SpiTests.cpp
    unit/TwiTests.cpp
    unit/SignalRecorderTests.cpp
    unit/LoaderTests.cpp
    unit/SchedulerTests.cpp
    unit/AvrInstructionTests.cpp
    unit/OpcodeClassTests.cpp
    unit/AvrInterruptTests.cpp
    unit/GpioTests.cpp
    unit/Timer0Tests.cpp
    unit/UsartTests.cpp
    unit/AvrXtPeripheralTests.cpp
    unit/EepromAdcTests.cpp
    unit/AtdfTests.cpp
    unit/GifTests.cpp
    unit/ScenarioTests.cpp
    integration/FirmwareTests.cpp)
target_link_libraries(siliconforge_tests PRIVATE SiliconForge::mcu SiliconForge::circuit SiliconForge::scenario SiliconForge::atdf SiliconForge::fpga
    SiliconForge::gif SiliconForge_options WebFront::Bdd)
# The unit tests of the scenario engine reach its SHA-256.
target_include_directories(siliconforge_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(siliconforge_tests PRIVATE SILICONFORGE_MCU_DIR="${PROJECT_SOURCE_DIR}/mcus" SILICONFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}" SILICONFORGE_FIRMWARE_DIR="${SILICONFORGE_FIRMWARE_DIR}")
if(SILICONFORGE_FIRMWARE_FROM_SOURCE)
    target_compile_definitions(siliconforge_tests PRIVATE SILICONFORGE_FIRMWARE_FROM_SOURCE)
    add_dependencies(siliconforge_tests firmware)
endif()
if(AVR_OBJDUMP)
    # An independent reading of the instruction set for the classification of the opcodes (ADR 0006).
    target_compile_definitions(siliconforge_tests PRIVATE SILICONFORGE_AVR_OBJDUMP="${AVR_OBJDUMP}")
endif()
# The opcodes executed by the tests feed the qualification matrix (ADR 0006): one file per test process.
webfront_bdd_discover_tests(siliconforge_tests PROPERTIES TIMEOUT 60 LABELS fast
    ENVIRONMENT "SILICONFORGE_OPCODE_COVERAGE=${PROJECT_BINARY_DIR}/qualification/coverage/tests")

add_subdirectory(qualification)

add_test(NAME Atdf2JsonCommandLine
    COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:atdf2json> -DWORK=${CMAKE_CURRENT_BINARY_DIR}/Atdf2JsonCommandLine
            -P ${CMAKE_CURRENT_SOURCE_DIR}/Atdf2JsonCliTests.cmake)
set_tests_properties(Atdf2JsonCommandLine PROPERTIES TIMEOUT 30 LABELS fast)

# The bench is available with or without the window.
add_test(NAME BenchCommandLine
    COMMAND ${CMAKE_COMMAND} -DBENCH=$<TARGET_FILE:siliconforge> -DSOURCE=${PROJECT_SOURCE_DIR}
            -DFIRMWARE=${SILICONFORGE_FIRMWARE_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/BenchCommandLine
            -P ${CMAKE_CURRENT_SOURCE_DIR}/BenchCliTests.cmake)
set_tests_properties(BenchCommandLine PROPERTIES TIMEOUT 60 LABELS fast)

# The acceptance of the ATtiny424 and the ATmega2560 (#103, docs/QUALIFICATION.md): their acceptance firmware in the
# integration tests, then their bench scenarios, whose observations it writes in TargetsAcceptance/observations.md.
add_test(NAME TargetsAcceptance
    COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_FILE:siliconforge> -DTESTS=$<TARGET_FILE:siliconforge_tests>
            -DSOURCE=${PROJECT_SOURCE_DIR} -DFIRMWARE=${SILICONFORGE_FIRMWARE_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/TargetsAcceptance
            -P ${CMAKE_CURRENT_SOURCE_DIR}/TargetsAcceptance.cmake)
set_tests_properties(TargetsAcceptance PROPERTIES TIMEOUT 120 LABELS "fast;acceptance")

# The PWM correction loop of docs/FOUNDRY.md (#61): the agent builds its change with the chain of the project, which
# needs avr-gcc, and reviews it with Git.
find_program(GIT_PROGRAM git)
if(SILICONFORGE_FIRMWARE_FROM_SOURCE AND GIT_PROGRAM)
    set(SILICONFORGE_FOUNDRY 1)
    add_test(NAME FoundryCommandLine
        COMMAND ${CMAKE_COMMAND} -DBENCH=$<TARGET_FILE:siliconforge> -DSOURCE=${PROJECT_SOURCE_DIR}
                -DPROJECT=${CMAKE_CURRENT_BINARY_DIR}/foundry-cli-project -DMAKE=${MAKE_PROGRAM}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/FoundryCliTests.cmake)
    set_tests_properties(FoundryCommandLine PROPERTIES TIMEOUT 180 LABELS fast)
else()
    message(STATUS "FoundryCommandLine and UI-Foundry skipped: they need avr-gcc, make and git")
endif()

# Explicit opt-in target for profiling; not part of CTest or the default build.
add_executable(siliconforge_mcu_bench EXCLUDE_FROM_ALL bench/McuBench.cpp)
target_link_libraries(siliconforge_mcu_bench PRIVATE SiliconForge::mcu SiliconForge_options)

# The speed of the electrical model (#136, docs/benchmarks/circuit-transient.json). A short run keeps it working; the
# figures come from a Release build run by hand, with the default duration.
add_executable(siliconforge_circuit_bench bench/CircuitBench.cpp)
target_link_libraries(siliconforge_circuit_bench PRIVATE SiliconForge::mcu SiliconForge::circuit SiliconForge_options)
target_compile_definitions(siliconforge_circuit_bench PRIVATE SILICONFORGE_FIRMWARE_DIR="${SILICONFORGE_FIRMWARE_DIR}")
if(SILICONFORGE_FIRMWARE_FROM_SOURCE)
    add_dependencies(siliconforge_circuit_bench firmware)
endif()
add_test(NAME CircuitBenchSmoke COMMAND siliconforge_circuit_bench --seconds 0.05 --rounds 1)

# The speed of the FPGA engine (#328, docs/benchmarks/fpga-engine.json). A short run keeps it working.
add_executable(siliconforge_fpga_bench bench/FpgaBench.cpp)
target_link_libraries(siliconforge_fpga_bench PRIVATE SiliconForge::fpga SiliconForge_options)
target_compile_definitions(siliconforge_fpga_bench PRIVATE SILICONFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME FpgaBenchSmoke COMMAND siliconforge_fpga_bench --seconds 0.002 --rounds 1)
set_tests_properties(CircuitBenchSmoke PROPERTIES TIMEOUT 60 LABELS fast)

# The dispatch comparison of docs/MCU-DESCRIPTIONS.md (Linux: CPU affinity, perf). A short run with the same binary in
# the three roles keeps it working; real measures use three Release builds and the documented options.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(siliconforge_compare_dispatch bench/CompareDispatch.cpp)
    target_link_libraries(siliconforge_compare_dispatch PRIVATE nlohmann_json::nlohmann_json SiliconForge_options)
    if(SILICONFORGE_BUILD_APP)
        add_test(NAME CompareDispatchSmoke COMMAND siliconforge_compare_dispatch
            --baseline $<TARGET_FILE:siliconforge> --large $<TARGET_FILE:siliconforge> --compact $<TARGET_FILE:siliconforge>
            --firmware ${SILICONFORGE_FIRMWARE_DIR}/blink.hex --output ${CMAKE_CURRENT_BINARY_DIR}/compare-dispatch-smoke.json
            --blocks 6 --seconds 0.05 --warmup-seconds 0 --resamples 100)
        set_tests_properties(CompareDispatchSmoke PROPERTIES TIMEOUT 60 LABELS fast)
    endif()
endif()

if(SILICONFORGE_BUILD_APP)
    add_test(NAME CliHelpRejectsInvalidOptions
        COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_FILE:siliconforge> -P ${CMAKE_CURRENT_SOURCE_DIR}/CliHelpTests.cmake)
    set_tests_properties(CliHelpRejectsInvalidOptions PROPERTIES TIMEOUT 15 LABELS fast)
    add_test(NAME McuCommandLine
        COMMAND ${CMAKE_COMMAND} -DAPP=$<TARGET_FILE:siliconforge> -DSOURCE=${PROJECT_SOURCE_DIR}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/McuCommandLine -P ${CMAKE_CURRENT_SOURCE_DIR}/McuCliTests.cmake)
    set_tests_properties(McuCommandLine PROPERTIES TIMEOUT 60 LABELS fast)
    add_executable(siliconforge_bridge_tests integration/WebBridgeTests.cpp integration/BenchWindowTests.cpp integration/TerminalTests.cpp integration/ProjectTests.cpp
        integration/AgentToolsTests.cpp integration/ApplicationMcpTests.cpp integration/SessionTests.cpp integration/BuildTests.cpp support/Main.cpp)
    add_dependencies(siliconforge_bridge_tests siliconforge)
    siliconforge_heavy_compile(siliconforge_bridge_tests siliconforge_heavy)  # Two of its files include WebBridge.hpp
    target_link_libraries(siliconforge_bridge_tests PRIVATE SiliconForge::bridge SiliconForge_options WebFront::Bdd)
    target_compile_definitions(siliconforge_bridge_tests PRIVATE SILICONFORGE_APP="$<TARGET_FILE:siliconforge>" SILICONFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}" SILICONFORGE_FIRMWARE_DIR="${SILICONFORGE_FIRMWARE_DIR}")
    # A minute each: the two scenarios that build a design with the open toolchain of the machine (tag [toolchain],
    # skipped where it is not installed) run a synthesis, a place and route and a bitstream, six seconds on the
    # machine they were written on; every other scenario lasts well under a second.
    webfront_bdd_discover_tests(siliconforge_bridge_tests PROPERTIES TIMEOUT 60 LABELS fast)

    # The interface is embedded in the executable: a change of ui/ is tested once the application is built again, which
    # takes minutes. With this option the specs are given the interface of the source tree, in front of the embedded
    # one (--ui): a change of ui/ is tested at once. For development only: what is delivered is the embedded interface,
    # which a build without the option tests, as the CI does. A file removed from ui/ is still served from the executable.
    option(SILICONFORGE_UI_FROM_SOURCES "The interface specs run ui/ of the source tree, without rebuilding the application" OFF)
    set(_ui_from_sources "")
    if(SILICONFORGE_UI_FROM_SOURCES)
        set(_ui_from_sources --ui "${PROJECT_SOURCE_DIR}/ui")
    endif()
    # A window started with nothing named opens on the welcome screen (#312): its own specs see it, the others do not.
    set(_ui_welcome_args ${_ui_from_sources})
    list(APPEND _ui_from_sources --no-welcome)

    # The project directory of the bench (it works on the scenarios and runs of the working directory).
    macro(siliconforge_ui_bench_project directory)
        file(REMOVE_RECURSE ${directory})
        file(COPY ${PROJECT_SOURCE_DIR}/scenarios/pwm-setpoint.json DESTINATION ${directory}/scenarios)
        file(COPY ${PROJECT_SOURCE_DIR}/circuits/arduino-demo.json DESTINATION ${directory}/circuits)
        file(COPY ${PROJECT_SOURCE_DIR}/firmware/prebuilt/pwm_setpoint.hex DESTINATION ${directory}/firmware/prebuilt)
    endmacro()

    # The agent terminal (#55) and the editor of the sources (#56) on a native frontend, with the shell of the terminal
    # standing for the agent. The terminal runs in `bench_project`; the editor in a directory of its own, remade before
    # each run since the test edits it. A macro, not a function: the tests are registered in the caller's scope.
    macro(siliconforge_add_agent_ui_tests frontend bench_project)
        webfront_add_jasmine_test(NAME UI-Terminal TARGET siliconforge_ui_test FRONTEND ${frontend}
            SPECS ui/support.js ui/terminal.spec.js ARGS ${_ui_from_sources} --port 0)
        # Started as from the terminal of an IDE running an agent: the client must not inherit that session.
        set_tests_properties(UI-Terminal PROPERTIES WORKING_DIRECTORY ${bench_project}
            ENVIRONMENT "CLAUDE_CODE_SSE_PORT=51234;CLAUDECODE=1;TERM_PROGRAM=vscode;VSCODE_GIT_IPC_HANDLE=/tmp/none;CLAUDE_CODE_USE_BEDROCK=1")
        set(_ui_editor_project ${CMAKE_CURRENT_BINARY_DIR}/ui-editor-project)
        add_test(NAME UI-Editor-Project COMMAND ${CMAKE_COMMAND} -DPROJECT=${_ui_editor_project} -P ${CMAKE_CURRENT_SOURCE_DIR}/EditorProject.cmake)
        set_tests_properties(UI-Editor-Project PROPERTIES FIXTURES_SETUP ui-editor-project)
        webfront_add_jasmine_test(NAME UI-Editor TARGET siliconforge_ui_test FRONTEND ${frontend}
            SPECS ui/support.js ui/editor.spec.js ARGS ${_ui_from_sources} --port 0)
        set_tests_properties(UI-Editor PROPERTIES WORKING_DIRECTORY ${_ui_editor_project} FIXTURES_REQUIRED ui-editor-project)
        # Opt-in qualification of the clients installed on the machine (docs/TERMINAL.md): no test of the suite needs one.
        webfront_add_jasmine_test(NAME UI-TerminalClients TARGET siliconforge_ui_test FRONTEND ${frontend}
            SPECS ui/support.js ui/terminal-clients.spec.js ARGS ${_ui_from_sources} --port 0 TIMEOUT 400)
        # The helper gives the browser a throwaway XDG profile under build/ and exports the real roots, which the clients
        # get back (terminal::clientEnvironment, WebFront#664).
        set_tests_properties(UI-TerminalClients PROPERTIES WORKING_DIRECTORY ${bench_project})
        set_property(TEST UI-Terminal UI-Editor UI-Editor-Project UI-TerminalClients APPEND PROPERTY LABELS ui)
    endmacro()

    get_target_property(_ui_webfront_definitions WebFront::WebFront INTERFACE_COMPILE_DEFINITIONS)
    set(_ui_frontend "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _ui_webfront_definitions MATCHES "WEBFRONT_EMBED_WEBKITGTK")
        set(_ui_frontend WebKitGTK)
        set(_ui_option WEBFRONT_EMBED_WEBKITGTK)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND _ui_webfront_definitions MATCHES "WEBFRONT_EMBED_WKWEBVIEW")
        set(_ui_frontend WKWebView)
        set(_ui_option WEBFRONT_EMBED_WKWEBVIEW)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND _ui_webfront_definitions MATCHES "WEBFRONT_EMBED_WEBVIEW2")
        set(_ui_frontend WebView2)
        set(_ui_option WEBFRONT_EMBED_WEBVIEW2)
    endif()
    if(_ui_frontend)
        # WebFront's autodetected option is scoped to its subdirectory; expose it to the helper's validation.
        set(${_ui_option} ON)
        add_executable(siliconforge_ui_test ${SILICONFORGE_APPLICATION_SOURCES})
        siliconforge_heavy_compile(siliconforge_ui_test siliconforge_application)  # The application again: never with the other
        if(SILICONFORGE_FIRMWARE_FROM_SOURCE)
            add_dependencies(siliconforge_ui_test firmware)
        endif()
        target_link_libraries(siliconforge_ui_test PRIVATE SiliconForge::bridge SiliconForge_options)
        webfront_add_jasmine_test(NAME UI-Uart TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/board.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/uart_echo.hex)
        webfront_add_jasmine_test(NAME UI-Blink TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/blink.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex)
        webfront_add_jasmine_test(NAME UI-Led TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/led.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex)
        # The circuit editor (#119, ADR 0013): select, move, delete and undo every part of two circuits.
        webfront_add_jasmine_test(NAME UI-CircuitEditor TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # Several parts at once (#120): lasso, group moves, duplicate, copy and paste, quarter turns.
        webfront_add_jasmine_test(NAME UI-CircuitEditorMulti TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-multi.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # Wiring (#121): wires drawn with the pointer and the keyboard, painted, plugged elsewhere, and the nets lit.
        webfront_add_jasmine_test(NAME UI-CircuitEditor-Wires TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-wires.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 200)
        # The dock of the common parts (#124), on a circuit and on a bare board.
        webfront_add_jasmine_test(NAME UI-CircuitEditorDock TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-dock.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        webfront_add_jasmine_test(NAME UI-CircuitEditorDockBare TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-dock-bare.spec.js ARGS ${_ui_from_sources} --port 0 --circuit none TIMEOUT 200)
        # Navigating the circuit (#127): zoom, pan, fit and the memory of the view.
        webfront_add_jasmine_test(NAME UI-CircuitEditorView TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-view.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The palette of the catalog (#125): search, list, preview and choice.
        webfront_add_jasmine_test(NAME UI-CircuitEditorPalette TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-palette.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The diagnostics of the circuit (#128): badges, corrections, F8, the short-circuit alert.
        webfront_add_jasmine_test(NAME UI-CircuitEditorDiagnostics TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-diagnostics.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # What the agent builds, shown on the board (#134): the journal, the halo, Undo.
        webfront_add_jasmine_test(NAME UI-CircuitEditorAgent TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-agent.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The first batch of discrete components (#131): the RGB LED, the buzzer, the capacitor and the inductor.
        webfront_add_jasmine_test(NAME UI-CircuitEditorComponents TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-components.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # Inputs and sensors (#132): the slide and DIP switches, the keypad, the photoresistor and the thermistor.
        webfront_add_jasmine_test(NAME UI-CircuitEditorInputs TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-inputs.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The parts that speak a protocol (#133): the 74HC595, the servo, the relay module, the WS2812 strip, the DS18B20 and the LM75.
        webfront_add_jasmine_test(NAME UI-CircuitEditorProtocol TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-protocol.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The journey of the recipe, by gestures, with the automatic checks of accessibility and the list of the shortcuts (#135).
        # The journey of the recipe (#135): it saves in a project directory of its own, and loads the firmware given here.
        set(_ui_journey_project ${CMAKE_CURRENT_BINARY_DIR}/ui-journey-project)
        add_test(NAME UI-CircuitEditorJourney-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -DPROJECT=${_ui_journey_project}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/CircuitFilesProject.cmake)
        set_tests_properties(UI-CircuitEditorJourney-Project PROPERTIES FIXTURES_SETUP ui-journey-project LABELS ui)
        set(_ui_journey_hex "")
        foreach(_firmware blink blink_mega)
            file(READ ${PROJECT_SOURCE_DIR}/firmware/prebuilt/${_firmware}.hex _hex)
            string(REPLACE "\r" "" _hex "${_hex}")
            string(REPLACE "\n" "\\n" _hex "${_hex}")
            list(APPEND _ui_journey_hex "\"${_hex}\"")
        endforeach()
        list(GET _ui_journey_hex 0 _blink)
        list(GET _ui_journey_hex 1 _blink_mega)
        file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ui-journey-fixtures.js "window.sfJourney = {blink: ${_blink}, blinkMega: ${_blink_mega}};\n")
        webfront_add_jasmine_test(NAME UI-CircuitEditorJourney TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ${CMAKE_CURRENT_BINARY_DIR}/ui-journey-fixtures.js ui/circuit-editor-journey.spec.js
            ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 600)
        set_tests_properties(UI-CircuitEditorJourney PROPERTIES WORKING_DIRECTORY ${_ui_journey_project} FIXTURES_REQUIRED ui-journey-project)
        # The inspector of the circuit editor (#122): the properties of the selection, set while the chip runs.
        webfront_add_jasmine_test(NAME UI-CircuitEditorLoad TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-load.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        webfront_add_jasmine_test(NAME UI-CircuitEditorShortcuts TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-shortcuts.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The application menu of the native window (ui/menu.js): installed by the page, chosen through the window itself.
        webfront_add_jasmine_test(NAME UI-Menu TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/menu.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        # The environments and the chips of the New card (#312): tiles, the list of the microcontrollers as their model.
        webfront_add_jasmine_test(NAME UI-Environments TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/environments.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        # The welcome screen of a window started with nothing named (#312).
        webfront_add_jasmine_test(NAME UI-Welcome TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/welcome.spec.js ARGS ${_ui_welcome_args} --port 0 TIMEOUT 120)
        # The window composed from the environment of its chip (#313): recomposed without reloading, a layout per
        # environment, the examples and the dropped files that follow it.
        webfront_add_jasmine_test(NAME UI-EnvironmentWindow TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/environment-window.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 180)
        # What the window shows of a processor (#315): the registers, the flags and the Debug view from the provider of
        # its architecture, the lamp of the LED of the board from the description of the chip.
        webfront_add_jasmine_test(NAME UI-ProcessorViews TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/processor-views.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 180)
        # A chip without a processor in the window (#305): an FPGA selected, its frames, what only a processor does.
        webfront_add_jasmine_test(NAME UI-Fpga TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/fpga.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        # An FPGA project in the window (#337): the New card, the adapter, a design loaded, the example that blinks.
        webfront_add_jasmine_test(NAME UI-FpgaProject TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/fpga-project.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 240)
        # The signals of the design of an FPGA in the window (#347): chosen by their path, drawn as they change, exported.
        webfront_add_jasmine_test(NAME UI-DesignSignals TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/design-signals.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The design of an FPGA opened from the dialogs of the system: its netlist, then its constraints (#337).
        webfront_add_jasmine_test(NAME UI-OpenDesign TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/open-design.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        set_property(TEST UI-OpenDesign APPEND PROPERTY ENVIRONMENT "SILICONFORGE_TEST_CHOSEN_NETLIST=${PROJECT_SOURCE_DIR}/designs/blink/blink.json")
        set_property(TEST UI-OpenDesign APPEND PROPERTY ENVIRONMENT "SILICONFORGE_TEST_CHOSEN_CONSTRAINTS=${PROJECT_SOURCE_DIR}/designs/blink/tang-nano-4k.cst")
        # The pinout follows the package (#314): two sides for a DIP, four for a flat pack; what a design is made of.
        webfront_add_jasmine_test(NAME UI-PinoutPackage TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/pinout-package.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        # The cost of a frame, by consumer of the page (#308): the reference of docs/benchmarks/ui-render-cost.json.
        webfront_add_jasmine_test(NAME UI-RenderCost TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/render-cost.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 240)
        # The start of the page (#310): what it loads, and the reference of docs/benchmarks/ui-startup.json.
        # Its project directory holds one file, which the Sources open: Prism is loaded for it, not before.
        set(_ui_startup_project ${CMAKE_CURRENT_BINARY_DIR}/ui-startup-project)
        file(WRITE ${_ui_startup_project}/notes.json "{\"read\": \"by the Sources\"}\n")
        webfront_add_jasmine_test(NAME UI-Startup TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/startup.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        set_tests_properties(UI-Startup PROPERTIES WORKING_DIRECTORY ${_ui_startup_project})
        # The registry of the page (ui/registry.js): the views and the menu are drawn from the panels and commands it holds.
        webfront_add_jasmine_test(NAME UI-Registry TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/registry.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        # The entries of the File menu that open a file: the variable answers in place of the dialog of the system.
        webfront_add_jasmine_test(NAME UI-OpenFile TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/open-file.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        set_property(TEST UI-OpenFile APPEND PROPERTY ENVIRONMENT "SILICONFORGE_TEST_CHOSEN_FILE=${SILICONFORGE_FIRMWARE_DIR}/demo.hex")
        set_property(TEST UI-OpenFile APPEND PROPERTY ENVIRONMENT "SILICONFORGE_TEST_SAVED_FILE=${CMAKE_CURRENT_BINARY_DIR}/exported-circuit.json")
        # The separators of the work area (ui/layout.js): drag, arrows, limits, and the sizes kept.
        webfront_add_jasmine_test(NAME UI-Layout TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/layout.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The views in a window of their own (ui/views.js): the panel leaves, the board takes its place, the panel comes back.
        webfront_add_jasmine_test(NAME UI-Views TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/views.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The Debug view of the CPU section (ui/debug.js): listing around the program counter, breakpoints, registers, memory.
        webfront_add_jasmine_test(NAME UI-Debug TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/debug.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 240)
        # Step over a call, the calls found on the stack, watchpoints: a firmware that calls functions and writes a timer register.
        webfront_add_jasmine_test(NAME UI-DebugCalls TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/debug-calls.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/demo.hex TIMEOUT 240)
        # The sections of the Bench tab fold to their header; --workspace: a directory with no scenario and no run.
        webfront_add_jasmine_test(NAME UI-Sections TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sections.spec.js ARGS ${_ui_from_sources} --port 0 --workspace ${CMAKE_CURRENT_BINARY_DIR} ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 120)
        webfront_add_jasmine_test(NAME UI-CircuitEditorInspector TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-inspector.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The support of the circuit (#129): the formats of breadboard, the board of the chip, and a change that removes parts.
        webfront_add_jasmine_test(NAME UI-CircuitEditorBoards TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-boards.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The discrete parts of the first batch (#131): placed, turned, set and undone, and their examples.
        webfront_add_jasmine_test(NAME UI-CircuitEditorDiscretes TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-discretes.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The board of the microcontroller beside the breadboard (#130): the Mega 2560, its connectors, its wires.
        webfront_add_jasmine_test(NAME UI-CircuitEditorMcuBoard TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-mcu-board.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # The layout of the window does not depend on what the board shows: its height, the starters, the card of Save.
        webfront_add_jasmine_test(NAME UI-CircuitEditorLayout TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-layout.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        # Starting from nothing and saving (#126): New, the starters, Ctrl+S in a project directory remade before each run.
        set(_ui_circuit_files_project ${CMAKE_CURRENT_BINARY_DIR}/ui-circuit-files-project)
        add_test(NAME UI-CircuitEditorFiles-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -DPROJECT=${_ui_circuit_files_project}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/CircuitFilesProject.cmake)
        set_tests_properties(UI-CircuitEditorFiles-Project PROPERTIES FIXTURES_SETUP ui-circuit-files-project LABELS ui)
        webfront_add_jasmine_test(NAME UI-CircuitEditorFiles TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/circuit-editor-files.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 400)
        set_tests_properties(UI-CircuitEditorFiles PROPERTIES WORKING_DIRECTORY ${_ui_circuit_files_project} FIXTURES_REQUIRED ui-circuit-files-project)
        # Building the project from the window (#346): the commands of the manifest shown, run, their messages and output,
        # in a project directory remade before each run since the test rewrites the manifest.
        set(_ui_build_project ${CMAKE_CURRENT_BINARY_DIR}/ui-build-project)
        add_test(NAME UI-Build-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -DPROJECT=${_ui_build_project}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/BuildProject.cmake)
        set_tests_properties(UI-Build-Project PROPERTIES FIXTURES_SETUP ui-build-project LABELS ui)
        webfront_add_jasmine_test(NAME UI-Build TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/build.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 180)
        set_tests_properties(UI-Build PROPERTIES WORKING_DIRECTORY ${_ui_build_project} FIXTURES_REQUIRED ui-build-project)
        # Starting a design from the window (#384), in an empty project directory remade before each run.
        set(_ui_start_project ${CMAKE_CURRENT_BINARY_DIR}/ui-start-design-project)
        add_test(NAME UI-StartDesign-Project COMMAND ${CMAKE_COMMAND} -DPROJECT=${_ui_start_project} -P ${CMAKE_CURRENT_SOURCE_DIR}/EmptyProject.cmake)
        set_tests_properties(UI-StartDesign-Project PROPERTIES FIXTURES_SETUP ui-start-design-project LABELS ui)
        webfront_add_jasmine_test(NAME UI-StartDesign TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/start-design.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 180)
        set_tests_properties(UI-StartDesign PROPERTIES WORKING_DIRECTORY ${_ui_start_project} FIXTURES_REQUIRED ui-start-design-project)
        # The editor for a design (#380): Verilog and VHDL colored, the lines numbered, those a build named marked. In a
        # project of its own, made the same way: the test rewrites its manifest too.
        set(_ui_hdl_project ${CMAKE_CURRENT_BINARY_DIR}/ui-hdl-editor-project)
        add_test(NAME UI-HdlEditor-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -DPROJECT=${_ui_hdl_project}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/BuildProject.cmake)
        set_tests_properties(UI-HdlEditor-Project PROPERTIES FIXTURES_SETUP ui-hdl-editor-project LABELS ui)
        webfront_add_jasmine_test(NAME UI-HdlEditor TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/hdl-editor.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 180)
        set_tests_properties(UI-HdlEditor PROPERTIES WORKING_DIRECTORY ${_ui_hdl_project} FIXTURES_REQUIRED ui-hdl-editor-project)
        webfront_add_jasmine_test(NAME UI-LedRealtime TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/led-realtime.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex)
        # Files chosen in the window: the spec reads its firmware and MCU description from a generated script. The
        # committed prebuilt firmware is used so that the fixtures exist at configure time.
        file(READ ${PROJECT_SOURCE_DIR}/mcus/atmega328p.json _ui_mcu_fixture)
        file(READ ${PROJECT_SOURCE_DIR}/firmware/prebuilt/blink.hex _ui_hex_fixture)
        string(REPLACE "\r" "" _ui_hex_fixture "${_ui_hex_fixture}")
        string(REPLACE "\n" "\\n" _ui_hex_fixture "${_ui_hex_fixture}")
        file(READ ${PROJECT_SOURCE_DIR}/circuits/led-buttons.json _ui_circuit_fixture)
        file(READ ${PROJECT_SOURCE_DIR}/circuits/arduino-demo.json _ui_demo_fixture)
        file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ui-fixtures.js
            "window.sfFixtures = {mcu: ${_ui_mcu_fixture}, hex: \"${_ui_hex_fixture}\", circuit: ${_ui_circuit_fixture}, demo: ${_ui_demo_fixture}};\n")
        webfront_add_jasmine_test(NAME UI-Files TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ${CMAKE_CURRENT_BINARY_DIR}/ui-fixtures.js ui/files.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex)
        # The instruments on the demonstration circuit, then the circuits themselves: the 7-segment counter given on the
        # command line, the circuits chosen and loaded from the page. Both use the firmware embedded in the application.
        webfront_add_jasmine_test(NAME UI-Instruments TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/instruments.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/demo.hex)
        webfront_add_jasmine_test(NAME UI-Devices TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/devices.spec.js ARGS ${_ui_from_sources} --port 0 --circuit bench-demo ${SILICONFORGE_FIRMWARE_DIR}/demo.hex)
        # The interface of the service (--saas, ADR 0012): the window opens a session of its own, in a data directory
        # made by the application. Then the sessions by URL (#93), and their limit with a grace delay of one second.
        # Last, a session opened again from its directory (#94): with one emulation at a time, the first session has
        # stopped and saved its state when the second one opens. The same way, the ATtiny424 and the ATmega2560 chosen
        # in two sessions come back with their pinouts (#102).
        file(REMOVE_RECURSE ${CMAKE_CURRENT_BINARY_DIR}/ui-saas-data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-data
             ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-full-data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-restore-data
             ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-targets-data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-shared-data)
        webfront_add_jasmine_test(NAME UI-Saas TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/saas.spec.js ARGS ${_ui_from_sources} --port 0 --saas --data ${CMAKE_CURRENT_BINARY_DIR}/ui-saas-data)
        webfront_add_jasmine_test(NAME UI-Sessions TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sessions.spec.js ARGS ${_ui_from_sources} --port 0 --saas --data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-data)
        webfront_add_jasmine_test(NAME UI-SessionsShared TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sessions-shared.spec.js
            ARGS ${_ui_from_sources} --port 0 --saas --max-sessions 2 --data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-shared-data)
        webfront_add_jasmine_test(NAME UI-SessionsFull TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sessions-full.spec.js
            ARGS ${_ui_from_sources} --port 0 --saas --max-sessions 1 --grace 1 --data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-full-data)
        webfront_add_jasmine_test(NAME UI-SessionsRestore TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sessions-restore.spec.js
            ARGS ${_ui_from_sources} --port 0 --saas --max-sessions 1 --grace 1 --data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-restore-data)
        webfront_add_jasmine_test(NAME UI-SessionsTargets TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/sessions-targets.spec.js
            ARGS ${_ui_from_sources} --port 0 --saas --max-sessions 1 --grace 1 --data ${CMAKE_CURRENT_BINARY_DIR}/ui-sessions-targets-data)
        webfront_add_jasmine_test(NAME UI-Generator TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/generator.spec.js ARGS ${_ui_from_sources} --port 0 --circuit generator-demo ${SILICONFORGE_FIRMWARE_DIR}/demo.hex)
        # The transient model (#136): an RC charging on A0, seen by the oscilloscope as a curve.
        webfront_add_jasmine_test(NAME UI-Transient TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/transient.spec.js ARGS ${_ui_from_sources} --port 0 --circuit rc-demo ${SILICONFORGE_FIRMWARE_DIR}/demo.hex)
        webfront_add_jasmine_test(NAME UI-Circuits TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ${CMAKE_CURRENT_BINARY_DIR}/ui-fixtures.js ui/circuits.spec.js
            ARGS ${_ui_from_sources} --port 0 --circuit seven-segment ${SILICONFORGE_FIRMWARE_DIR}/counter.hex)
        # MCU descriptions selected, loaded and rejected in the window (the former manual Playwright scenario).
        webfront_add_jasmine_test(NAME UI-Mcu TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ${CMAKE_CURRENT_BINARY_DIR}/ui-fixtures.js ui/mcu.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex)
        # The size of the pointer targets and the contrast of the text drawn in SVG (#200).
        webfront_add_jasmine_test(NAME UI-Accessibility TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/accessibility.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 200)
        # The same checks in a window under a high contrast theme of Windows (#200), the one engine of the application that
        # forces colours. Asked for by whoever turns the theme on: the CI does, no other build has this test.
        option(SILICONFORGE_UI_FORCED_COLORS "Register UI-ForcedColors: the system must be in a high contrast theme" OFF)
        if(SILICONFORGE_UI_FORCED_COLORS)
            webfront_add_jasmine_test(NAME UI-ForcedColors TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
                SPECS ui/support.js ui/forced-colors.js ui/accessibility.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 200)
        endif()
        # Screenshots of the real window for the documentation, each backed by an assertion.
        webfront_add_jasmine_test(NAME UI-Tour TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/tour.spec.js ARGS ${_ui_from_sources} --port 0)
        # The animation of the README and the pictures of the guide of the circuit editor (#135).
        webfront_add_jasmine_test(NAME UI-EditorTour TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/editor-tour.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The pictures of the stories of the editor, in both themes (#154); tools/editor-captures.sh copies them to docs/images.
        webfront_add_jasmine_test(NAME UI-EditorCaptures TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/editor-captures.spec.js ARGS ${_ui_from_sources} --port 0 ${SILICONFORGE_FIRMWARE_DIR}/blink.hex TIMEOUT 300)
        # The component catalog of the editor (#123): sf.catalog() and a preview of every type, in both themes.
        webfront_add_jasmine_test(NAME UI-Catalog TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/catalog.spec.js ARGS ${_ui_from_sources} --port 0)
        # The bench: a project directory of the build tree (the bench works on the scenarios and runs of the working
        # directory) with the example scenario and a variant whose first measurement cannot hold.
        set(_ui_bench_project ${CMAKE_CURRENT_BINARY_DIR}/ui-bench-project)
        siliconforge_ui_bench_project(${_ui_bench_project})
        file(READ ${PROJECT_SOURCE_DIR}/scenarios/pwm-setpoint.json _ui_bench_scenario)
        string(JSON _ui_bench_scenario SET "${_ui_bench_scenario}" name "\"PWM setpoint that cannot hold\"")
        string(JSON _ui_bench_scenario SET "${_ui_bench_scenario}" steps 1 measure expect "{\"value\": 50, \"tolerance\": 0.5}")
        file(WRITE ${_ui_bench_project}/scenarios/off-target.json "${_ui_bench_scenario}\n")
        # A run of about four seconds: long enough to check that the window stays served while a scenario runs.
        file(READ ${PROJECT_SOURCE_DIR}/scenarios/pwm-setpoint.json _ui_bench_scenario)
        string(JSON _ui_bench_scenario SET "${_ui_bench_scenario}" name "\"Twenty simulated seconds\"")
        string(JSON _ui_bench_scenario SET "${_ui_bench_scenario}" steps "[{\"wait\": \"20s\"}, {\"measure\": {\"id\": \"duty\", \"pin\": \"D6\", \"quantity\": \"dutyCycle\", \"window\": \"1ms\", \"expect\": {\"value\": 25, \"tolerance\": 0.5}}}]")
        file(WRITE ${_ui_bench_project}/scenarios/slow.json "${_ui_bench_scenario}\n")
        webfront_add_jasmine_test(NAME UI-Bench TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/bench.spec.js ARGS ${_ui_from_sources} --port 0)
        set_tests_properties(UI-Bench PROPERTIES WORKING_DIRECTORY ${_ui_bench_project})
        siliconforge_add_agent_ui_tests(${_ui_frontend} ${_ui_bench_project})
        # The PWM correction loop of docs/FOUNDRY.md (#61), in a project remade before each run since the agent changes it.
        if(SILICONFORGE_FOUNDRY)
            set(_ui_foundry_project ${CMAKE_CURRENT_BINARY_DIR}/ui-foundry-project)
            add_test(NAME UI-Foundry-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR} -DPROJECT=${_ui_foundry_project}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/FoundryProject.cmake)
            set_tests_properties(UI-Foundry-Project PROPERTIES FIXTURES_SETUP ui-foundry-project)
            webfront_add_jasmine_test(NAME UI-Foundry TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
                SPECS ui/support.js ui/foundry.spec.js ARGS ${_ui_from_sources} --port 0 TIMEOUT 300)
            set_tests_properties(UI-Foundry PROPERTIES WORKING_DIRECTORY ${_ui_foundry_project} FIXTURES_REQUIRED ui-foundry-project
                ENVIRONMENT "FOUNDRY_PATCHES=${CMAKE_CURRENT_SOURCE_DIR}/foundry"
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:siliconforge>")
            set_property(TEST UI-Foundry UI-Foundry-Project APPEND PROPERTY LABELS ui)
            # The same exercise with a real client (tests/ui/foundry-client.spec.js): opt-in, since it uses the account
            # of the user and an operator answers the questions of the client. Kept in Xvfb, off the desktop session.
            option(SILICONFORGE_FOUNDRY_CLIENT "Register UI-FoundryClient: the exercise of docs/FOUNDRY.md with a real client" OFF)
            if(SILICONFORGE_FOUNDRY_CLIENT)
                set(_ui_foundry_client_project ${CMAKE_CURRENT_BINARY_DIR}/ui-foundry-client-project)
                add_test(NAME UI-FoundryClient-Project COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR}
                    -DPROJECT=${_ui_foundry_client_project} -DRELAY=ON -P ${CMAKE_CURRENT_SOURCE_DIR}/FoundryProject.cmake)
                set_tests_properties(UI-FoundryClient-Project PROPERTIES FIXTURES_SETUP ui-foundry-client-project)
                webfront_add_jasmine_test(NAME UI-FoundryClient TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
                    SPECS ui/support.js ui/foundry-client.spec.js ARGS ${_ui_from_sources} --port 0 TIMEOUT 3600)
                set_tests_properties(UI-FoundryClient PROPERTIES WORKING_DIRECTORY ${_ui_foundry_client_project}
                    FIXTURES_REQUIRED ui-foundry-client-project ENVIRONMENT "GDK_BACKEND=x11"
                    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:siliconforge>;WAYLAND_DISPLAY=unset:")
            endif()
        endif()
        # The agent acting on the window through MCP (#76), in a project of its own: its runs must not meet those of UI-Bench.
        set(_ui_agent_project ${CMAKE_CURRENT_BINARY_DIR}/ui-agent-project)
        siliconforge_ui_bench_project(${_ui_agent_project})
        configure_file(ui/mcp-call.sh ${_ui_agent_project}/mcp-call.sh COPYONLY)
        webfront_add_jasmine_test(NAME UI-Agent TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/agent.spec.js ARGS ${_ui_from_sources} --port 0)
        set_tests_properties(UI-Agent PROPERTIES WORKING_DIRECTORY ${_ui_agent_project} LABELS ui
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:siliconforge>")
        # A client that does not join the MCP server of the window is reported (#169): a script stands for OpenCode.
        set(_ui_join_project ${CMAKE_CURRENT_BINARY_DIR}/ui-join-project)
        file(MAKE_DIRECTORY ${_ui_join_project})
        webfront_add_jasmine_test(NAME UI-AgentJoin TARGET siliconforge_ui_test FRONTEND ${_ui_frontend}
            SPECS ui/support.js ui/agent-join.spec.js ARGS ${_ui_from_sources} --port 0)
        set_tests_properties(UI-AgentJoin PROPERTIES WORKING_DIRECTORY ${_ui_join_project} LABELS ui
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${CMAKE_CURRENT_SOURCE_DIR}/ui/fake-client")
        # Every test of a window is labelled ui, whichever way it was registered above: `ctest -LE ui` opens none.
        get_property(_ui_tests DIRECTORY PROPERTY TESTS)
        list(FILTER _ui_tests INCLUDE REGEX "^UI-")
        set_property(TEST ${_ui_tests} APPEND PROPERTY LABELS ui)
    else()
        message(STATUS "Native UI tests skipped: they need WebFront's WebKitGTK (Linux), WKWebView (macOS) or WebView2 (Windows) frontend")
    endif()
endif()
