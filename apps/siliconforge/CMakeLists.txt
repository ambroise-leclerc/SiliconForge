# The example firmware (firmware/prebuilt/*.hex) is embedded, so that the interface offers ready-made demonstrations
# without a toolchain or a file to pick.
file(GLOB _firmware_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/firmware/prebuilt/*.hex")
list(SORT _firmware_files)
set(SILICONFORGE_FIRMWARE_ARRAYS "")
set(SILICONFORGE_FIRMWARE_VIEWS "")
foreach(_firmware_file IN LISTS _firmware_files)
    get_filename_component(_firmware_name "${_firmware_file}" NAME)
    string(MAKE_C_IDENTIFIER "${_firmware_name}" _firmware_id)
    siliconforge_embed_bytes("${_firmware_file}" _firmware_bytes)
    string(APPEND SILICONFORGE_FIRMWARE_ARRAYS
        "inline constexpr unsigned char firmware_${_firmware_id}[] = {\n${_firmware_bytes}\n};\n")
    string(APPEND SILICONFORGE_FIRMWARE_VIEWS "    {\"${_firmware_name}\", view(firmware_${_firmware_id})},\n")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_firmware_files})
# Their C sources (firmware/src/*.c) too: loading an example copies its source into a folder of the working directory, for the
# editor and the agent to work on.
file(GLOB _source_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/firmware/src/*.c")
list(SORT _source_files)
set(SILICONFORGE_SOURCE_ARRAYS "")
set(SILICONFORGE_SOURCE_VIEWS "")
foreach(_source_file IN LISTS _source_files)
    get_filename_component(_source_name "${_source_file}" NAME)
    string(MAKE_C_IDENTIFIER "${_source_name}" _source_id)
    siliconforge_embed_bytes("${_source_file}" _source_bytes)
    string(APPEND SILICONFORGE_SOURCE_ARRAYS
        "inline constexpr unsigned char source_${_source_id}[] = {\n${_source_bytes}\n};\n")
    string(APPEND SILICONFORGE_SOURCE_VIEWS "    {\"${_source_name}\", view(source_${_source_id})},\n")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_source_files})
# The designs shipped for the FPGAs (designs/<name>/): the netlist, the constraints and the source of each, by
# "<name>/<file>". The source is what a design started from the window begins with (Starter.hpp, #384).
file(GLOB _design_files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/designs/*/*.json" "${PROJECT_SOURCE_DIR}/designs/*/*.cst" "${PROJECT_SOURCE_DIR}/designs/*/*.v"
     "${PROJECT_SOURCE_DIR}/designs/*/*.vhd")
list(SORT _design_files)
set(SILICONFORGE_DESIGN_ARRAYS "")
set(SILICONFORGE_DESIGN_VIEWS "")
set(_design_id 0)
foreach(_design_file IN LISTS _design_files)
    file(RELATIVE_PATH _design_name "${PROJECT_SOURCE_DIR}/designs" "${_design_file}")
    math(EXPR _design_id "${_design_id} + 1")
    siliconforge_embed_bytes("${_design_file}" _design_bytes)
    string(APPEND SILICONFORGE_DESIGN_ARRAYS
        "inline constexpr unsigned char design_${_design_id}[] = {\n${_design_bytes}\n};\n")
    string(APPEND SILICONFORGE_DESIGN_VIEWS "    {\"${_design_name}\", view(design_${_design_id})},\n")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_design_files})
# The scenario of the demonstration, with which a new working directory of the service is seeded (Seed.hpp).
siliconforge_embed_bytes("${PROJECT_SOURCE_DIR}/scenarios/pwm-setpoint.json" SILICONFORGE_SEED_SCENARIO_BYTES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/scenarios/pwm-setpoint.json")
configure_file("${PROJECT_SOURCE_DIR}/cmake/EmbeddedFirmware.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFirmware.hpp" @ONLY)

# What the application and the tests of its bridge are built from.
add_library(SiliconForge_app INTERFACE)
add_library(SiliconForge::app ALIAS SiliconForge_app)
target_include_directories(SiliconForge_app INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(SiliconForge_app INTERFACE SiliconForge::mcu SiliconForge::circuit SiliconForge::scenario WebFront::WebFront)
# The interface is embedded in the executable (ADR 0012, decision 4): one file is all a deployment needs. --ui <dir>
# serves a directory in front of it during development, without rebuilding.
webfront_embed_directory(SiliconForge_app "${PROJECT_SOURCE_DIR}/ui" CLASS EmbeddedUI NAMESPACE siliconforge::app
    EXCLUDE "(^|/)[.]")
if(WIN32)
    # `siliconforge bench` reaches the window of its terminal over the loopback interface (LocalHttp.hpp); the
    # identifiers of the sessions of the service come from the system's generator (SessionStore.hpp).
    target_link_libraries(SiliconForge_app INTERFACE ws2_32 bcrypt)
endif()

# The bridge of an emulation, compiled once (#393): the application, its build for the interface specs and the tests of
# the MCP link it, where each compiled it again for every type of WebFront application it serves.
add_library(SiliconForge_bridge STATIC Bridge.cpp)
add_library(SiliconForge::bridge ALIAS SiliconForge_bridge)
target_link_libraries(SiliconForge_bridge PUBLIC SiliconForge::app PRIVATE SiliconForge_options)
siliconforge_heavy_compile(SiliconForge_bridge siliconforge_heavy)

# The sources of the application: main.cpp, and one unit for each type of WebFront application, with the native window
# and without it (Launch.hpp). The build for the interface specs compiles them again (tests/CMakeLists.txt).
set(SILICONFORGE_APPLICATION_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/ServeBrowser.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/ServeWindow.cpp"
    CACHE INTERNAL "The sources of the siliconforge executable")
add_executable(siliconforge ${SILICONFORGE_APPLICATION_SOURCES})
target_link_libraries(siliconforge PRIVATE SiliconForge::bridge SiliconForge_options)
siliconforge_heavy_compile(siliconforge siliconforge_application)  # See the root CMakeLists.txt
include(GNUInstallDirs)
install(TARGETS siliconforge RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT siliconforge)

get_target_property(_webfront_definitions WebFront::WebFront INTERFACE_COMPILE_DEFINITIONS)
if(_webfront_definitions MATCHES "WEBFRONT_EMBED_(WEBKITGTK|WEBVIEW2|WKWEBVIEW|CEF)")
    message(STATUS "siliconforge: native window (${CMAKE_MATCH_1})")
else()
    message(STATUS "siliconforge: no native window engine found, the interface opens in the system browser. "
                   "On Linux, install libwebkitgtk-6.0-dev (Ubuntu/Debian) or webkitgtk6.0-devel (Fedora) and run cmake again.")
endif()
