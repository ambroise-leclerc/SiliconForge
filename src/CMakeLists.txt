# JSON is parsed and validated only when a device is loaded.
CPMAddPackage(NAME nlohmann_json VERSION 3.12.0
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    OPTIONS "JSON_BuildTests OFF" "JSON_Install OFF")
set_property(TARGET nlohmann_json PROPERTY SYSTEM TRUE)
CPMAddPackage(NAME nlohmann_json_schema_validator VERSION 2.4.0
    URL https://github.com/pboettch/json-schema-validator/archive/refs/tags/2.4.0.tar.gz
    OPTIONS "JSON_VALIDATOR_BUILD_TESTS OFF" "JSON_VALIDATOR_BUILD_EXAMPLES OFF" "JSON_VALIDATOR_INSTALL OFF")
function(siliconforge_embed_bytes path variable)
    file(READ "${path}" _hex HEX)
    # Eight bytes per source line; no individual string literal and no oversized source line.
    string(REGEX REPLACE "................" "\\0\n" _lines "${_hex}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_lines}")
    set(${variable} "${_bytes}" PARENT_SCOPE)
endfunction()
# Every mcus/<name>.json is embedded under its file name (#303): a description added there is a built-in chip.
file(GLOB _mcu_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/mcus/*.json")
list(SORT _mcu_files)
set(SILICONFORGE_DESCRIPTION_ARRAYS "")
set(SILICONFORGE_DESCRIPTION_VIEWS "")
set(_mcu_id 0)
foreach(_mcu_file IN LISTS _mcu_files)
    # The name is the file name less its last extension; the array is numbered, so that two names never give one identifier.
    get_filename_component(_mcu "${_mcu_file}" NAME_WLE)
    math(EXPR _mcu_id "${_mcu_id} + 1")
    siliconforge_embed_bytes("${_mcu_file}" _mcu_bytes)
    string(APPEND SILICONFORGE_DESCRIPTION_ARRAYS
        "inline constexpr unsigned char description_${_mcu_id}[] = {\n${_mcu_bytes}\n};\n")
    string(APPEND SILICONFORGE_DESCRIPTION_VIEWS "    {\"${_mcu}\", view(description_${_mcu_id})},\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_mcu_file}")
endforeach()
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/mcu.schema.json" SILICONFORGE_MCU_SCHEMA_BYTES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/schemas/mcu.schema.json")
configure_file("${PROJECT_SOURCE_DIR}/cmake/EmbeddedDescriptions.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedDescriptions.hpp" @ONLY)

# Components and circuits (ADR 0005): the schemas, every components/<type>/component.json and the demonstration circuit
# are embedded, so that an installed binary does not depend on the source tree.
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/component.schema.json" SILICONFORGE_COMPONENT_SCHEMA_BYTES)
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/circuit.schema.json" SILICONFORGE_CIRCUIT_SCHEMA_BYTES)
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/circuit-operation.schema.json" SILICONFORGE_OPERATION_SCHEMA_BYTES)
# The categories of the component catalog (ADR 0013, decision 9) and their schema.
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/components/catalog.json" SILICONFORGE_CATALOG_BYTES)
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/catalog.schema.json" SILICONFORGE_CATALOG_SCHEMA_BYTES)
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/board.schema.json" SILICONFORGE_BOARD_SCHEMA_BYTES)
file(GLOB _circuit_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/circuits/*.json")
list(SORT _circuit_files)
set(SILICONFORGE_CIRCUIT_ARRAYS "")
set(SILICONFORGE_CIRCUIT_VIEWS "")
foreach(_circuit_file IN LISTS _circuit_files)
    get_filename_component(_circuit_name "${_circuit_file}" NAME_WE)
    string(MAKE_C_IDENTIFIER "${_circuit_name}" _circuit_id)
    siliconforge_embed_bytes("${_circuit_file}" _circuit_bytes)
    string(APPEND SILICONFORGE_CIRCUIT_ARRAYS
        "inline constexpr unsigned char circuit_${_circuit_id}[] = {\n${_circuit_bytes}\n};\n")
    string(APPEND SILICONFORGE_CIRCUIT_VIEWS "    {\"${_circuit_name}\", view(circuit_${_circuit_id})},\n")
endforeach()
# The starters of the empty state of the editor (#126), placed by the names of the pins they use.
file(GLOB _starter_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/circuits/starters/*.json")
list(SORT _starter_files)
set(SILICONFORGE_STARTER_VIEWS "")
foreach(_starter_file IN LISTS _starter_files)
    get_filename_component(_starter_name "${_starter_file}" NAME_WE)
    string(MAKE_C_IDENTIFIER "${_starter_name}" _starter_id)
    siliconforge_embed_bytes("${_starter_file}" _starter_bytes)
    string(APPEND SILICONFORGE_CIRCUIT_ARRAYS
        "inline constexpr unsigned char starter_${_starter_id}[] = {\n${_starter_bytes}\n};\n")
    string(APPEND SILICONFORGE_STARTER_VIEWS "    {\"${_starter_name}\", view(starter_${_starter_id})},\n")
endforeach()
file(GLOB _component_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/components/*/component.json")
list(SORT _component_files)
set(SILICONFORGE_COMPONENT_ARRAYS "")
set(SILICONFORGE_COMPONENT_VIEWS "")
set(SILICONFORGE_RENDERER_VIEWS "")
set(_renderer_files "")
foreach(_component_file IN LISTS _component_files)
    get_filename_component(_component_dir "${_component_file}" DIRECTORY)
    get_filename_component(_component_type "${_component_dir}" NAME)
    string(MAKE_C_IDENTIFIER "${_component_type}" _component_id)
    siliconforge_embed_bytes("${_component_file}" _component_bytes)
    string(APPEND SILICONFORGE_COMPONENT_ARRAYS
        "inline constexpr unsigned char component_${_component_id}[] = {\n${_component_bytes}\n};\n")
    string(APPEND SILICONFORGE_COMPONENT_VIEWS "    view(component_${_component_id}),\n")
    # A family of types may share one drawing: render-from names the type whose render.js serves this one.
    set(_renderer "${_component_dir}/render.js")
    if(EXISTS "${_component_dir}/render-from")
        file(STRINGS "${_component_dir}/render-from" _from LIMIT_COUNT 1)
        set(_renderer "${PROJECT_SOURCE_DIR}/components/${_from}/render.js")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_component_dir}/render-from")
    endif()
    if(EXISTS "${_renderer}")
        list(APPEND _renderer_files "${_renderer}")
        siliconforge_embed_bytes("${_renderer}" _renderer_bytes)
        string(APPEND SILICONFORGE_COMPONENT_ARRAYS
            "inline constexpr unsigned char renderer_${_component_id}[] = {\n${_renderer_bytes}\n};\n")
        string(APPEND SILICONFORGE_RENDERER_VIEWS "    {\"${_component_type}\", view(renderer_${_component_id})},\n")
    endif()
endforeach()
# The boards that carry a chip (#129), like the components: boards/<id>/board.json and its render.js.
file(GLOB _board_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/boards/*/board.json")
list(SORT _board_files)
set(SILICONFORGE_BOARD_ARRAYS "")
set(SILICONFORGE_BOARD_VIEWS "")
set(SILICONFORGE_BOARD_RENDERER_VIEWS "")
set(_board_renderer_files "")
foreach(_board_file IN LISTS _board_files)
    get_filename_component(_board_dir "${_board_file}" DIRECTORY)
    get_filename_component(_board_name "${_board_dir}" NAME)
    string(MAKE_C_IDENTIFIER "${_board_name}" _board_id)
    siliconforge_embed_bytes("${_board_file}" _board_bytes)
    string(APPEND SILICONFORGE_BOARD_ARRAYS
        "inline constexpr unsigned char board_${_board_id}[] = {\n${_board_bytes}\n};\n")
    string(APPEND SILICONFORGE_BOARD_VIEWS "    view(board_${_board_id}),\n")
    if(EXISTS "${_board_dir}/render.js")
        list(APPEND _board_renderer_files "${_board_dir}/render.js")
        siliconforge_embed_bytes("${_board_dir}/render.js" _board_renderer_bytes)
        string(APPEND SILICONFORGE_BOARD_ARRAYS
            "inline constexpr unsigned char board_renderer_${_board_id}[] = {\n${_board_renderer_bytes}\n};\n")
        string(APPEND SILICONFORGE_BOARD_RENDERER_VIEWS "    {\"${_board_name}\", view(board_renderer_${_board_id})},\n")
    endif()
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/schemas/board.schema.json" ${_board_files} ${_board_renderer_files}
    "${PROJECT_SOURCE_DIR}/schemas/component.schema.json" "${PROJECT_SOURCE_DIR}/schemas/circuit.schema.json"
    "${PROJECT_SOURCE_DIR}/schemas/circuit-operation.schema.json"
    "${PROJECT_SOURCE_DIR}/components/catalog.json" "${PROJECT_SOURCE_DIR}/schemas/catalog.schema.json"
    ${_circuit_files} ${_starter_files} ${_component_files} ${_renderer_files})
configure_file("${PROJECT_SOURCE_DIR}/cmake/EmbeddedCircuits.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedCircuits.hpp" @ONLY)

# Architecture-independent foundation: scheduler, pins, serial ports, debugger, firmware loaders.
add_library(SiliconForge_core STATIC
    core/Loader.cpp)
add_library(SiliconForge::core ALIAS SiliconForge_core)
target_include_directories(SiliconForge_core PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
siliconforge_require_cxx26(SiliconForge_core PUBLIC)
target_link_libraries(SiliconForge_core PRIVATE SiliconForge_options)

# AVR family: core and peripherals of the megaAVR devices and of the AVRxt ones (tinyAVR 0/1/2, megaAVR 0).
add_library(SiliconForge_avr STATIC
    arch/avr/Device.cpp
    arch/avr/AvrCore.cpp
    arch/avr/Instructions.cpp
    arch/avr/Opcodes.cpp
    arch/avr/peripherals/Gpio.cpp
    arch/avr/peripherals/Timer8.cpp
    arch/avr/peripherals/TimerA.cpp
    arch/avr/peripherals/Spi.cpp
    arch/avr/peripherals/Twi.cpp
    arch/avr/peripherals/Usart.cpp
    arch/avr/peripherals/UsartXt.cpp)
add_library(SiliconForge::avr ALIAS SiliconForge_avr)
target_link_libraries(SiliconForge_avr PUBLIC SiliconForge::core nlohmann_json::nlohmann_json PRIVATE SiliconForge_options)

# FPGA family (ADR 0014): the netlist Yosys writes is read here and made a design that runs, on a chip whose pins
# are those of its package.
# Every fpgas/<name>.json is embedded under its file name, with the schema of the family (#326).
file(GLOB _fpga_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/fpgas/*.json")
list(SORT _fpga_files)
set(SILICONFORGE_FPGA_ARRAYS "")
set(SILICONFORGE_FPGA_VIEWS "")
set(_fpga_id 0)
foreach(_fpga_file IN LISTS _fpga_files)
    get_filename_component(_fpga "${_fpga_file}" NAME_WLE)
    math(EXPR _fpga_id "${_fpga_id} + 1")
    siliconforge_embed_bytes("${_fpga_file}" _fpga_bytes)
    string(APPEND SILICONFORGE_FPGA_ARRAYS
        "inline constexpr unsigned char description_${_fpga_id}[] = {\n${_fpga_bytes}\n};\n")
    string(APPEND SILICONFORGE_FPGA_VIEWS "    {\"${_fpga}\", view(description_${_fpga_id})},\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_fpga_file}")
endforeach()
# The primitives a vendor's families model (#344): fpgas/primitives/<vendor>.json, a netlist of generic cells that
# Yosys made of fpgas/primitives/<vendor>.v, embedded under the name of the vendor.
file(GLOB _primitive_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/fpgas/primitives/*.json")
list(SORT _primitive_files)
set(SILICONFORGE_FPGA_PRIMITIVE_ARRAYS "")
set(SILICONFORGE_FPGA_PRIMITIVE_VIEWS "")
set(_primitive_id 0)
foreach(_primitive_file IN LISTS _primitive_files)
    get_filename_component(_vendor "${_primitive_file}" NAME_WLE)
    math(EXPR _primitive_id "${_primitive_id} + 1")
    siliconforge_embed_bytes("${_primitive_file}" _primitive_bytes)
    string(APPEND SILICONFORGE_FPGA_PRIMITIVE_ARRAYS
        "inline constexpr unsigned char primitives_${_primitive_id}[] = {\n${_primitive_bytes}\n};\n")
    string(APPEND SILICONFORGE_FPGA_PRIMITIVE_VIEWS "    {\"${_vendor}\", view(primitives_${_primitive_id})},\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_primitive_file}")
endforeach()
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/fpga.schema.json" SILICONFORGE_FPGA_SCHEMA_BYTES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/schemas/fpga.schema.json")
configure_file("${PROJECT_SOURCE_DIR}/cmake/EmbeddedFpga.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFpga.hpp" @ONLY)
add_library(SiliconForge_fpga STATIC
    arch/fpga/Netlist.cpp
    arch/fpga/Design.cpp
    arch/fpga/Clocks.cpp
    arch/fpga/Constraints.cpp
    arch/fpga/Trace.cpp
    arch/fpga/Device.cpp)
add_library(SiliconForge::fpga ALIAS SiliconForge_fpga)
target_link_libraries(SiliconForge_fpga PUBLIC SiliconForge::core nlohmann_json::nlohmann_json PRIVATE SiliconForge_options nlohmann_json_schema_validator)
target_include_directories(SiliconForge_fpga PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}")

# Concrete microcontrollers and the registry that creates them by name.
add_library(SiliconForge_mcu STATIC
    mcu/Atmega328p.cpp
    mcu/Registry.cpp
    mcu/Description.cpp)
add_library(SiliconForge::mcu ALIAS SiliconForge_mcu)
target_link_libraries(SiliconForge_mcu PUBLIC SiliconForge::avr SiliconForge::fpga PRIVATE SiliconForge_options nlohmann_json_schema_validator)
target_include_directories(SiliconForge_mcu PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}")

# Components and circuits described in JSON, checked against the component library.
add_library(SiliconForge_circuit STATIC
    circuit/Description.cpp
    circuit/Diagnostics.cpp
    circuit/Format.cpp
    circuit/Starters.cpp
    circuit/Tft.cpp
    circuit/Hd44780.cpp
    circuit/Pcf8574.cpp
    circuit/Peripherals.cpp
    circuit/Circuit.cpp)
add_library(SiliconForge::circuit ALIAS SiliconForge_circuit)
target_link_libraries(SiliconForge_circuit PUBLIC SiliconForge::core nlohmann_json::nlohmann_json PRIVATE SiliconForge_options nlohmann_json_schema_validator)
target_include_directories(SiliconForge_circuit PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}")

# Bench scenarios (ADR 0010): the engine shared by siliconforge bench and the window.
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/scenario.schema.json" SILICONFORGE_SCENARIO_SCHEMA_BYTES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/schemas/scenario.schema.json")
# The manifest of a project (ADR 0014, decision 5): its schema, with that of the scenarios a project holds.
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/schemas/project.schema.json" SILICONFORGE_PROJECT_SCHEMA_BYTES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/schemas/project.schema.json")
configure_file("${PROJECT_SOURCE_DIR}/cmake/EmbeddedScenario.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedScenario.hpp" @ONLY)
add_library(SiliconForge_scenario STATIC
    scenario/Scenario.cpp
    scenario/Project.cpp
    scenario/Sha256.cpp
    scenario/VcdClock.cpp)
add_library(SiliconForge::scenario ALIAS SiliconForge_scenario)
target_link_libraries(SiliconForge_scenario PUBLIC SiliconForge::mcu SiliconForge::circuit
    PRIVATE SiliconForge_options nlohmann_json_schema_validator)
target_include_directories(SiliconForge_scenario PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(SiliconForge_scenario PRIVATE SILICONFORGE_VERSION="${PROJECT_VERSION}")
