cmake_minimum_required(VERSION 3.31)

# `mkdir build && cd build && cmake .. && cmake --build .` gives an optimised build. Set before project(): with MSVC,
# project() itself sets the build type to Debug when none is given.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND NOT DEFINED CMAKE_BUILD_TYPE AND NOT DEFINED ENV{CMAKE_BUILD_TYPE})
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")
endif()

project(SiliconForge
    VERSION 0.1.0
    DESCRIPTION "Microcontroller emulator for fast firmware iteration, with a WebFront user interface"
    LANGUAGES CXX)

option(SILICONFORGE_BUILD_APP "Build the siliconforge application and its WebFront interface" ${PROJECT_IS_TOP_LEVEL})
option(SILICONFORGE_BUILD_TESTS "Build the SiliconForge tests" ${PROJECT_IS_TOP_LEVEL})
option(SILICONFORGE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(PROJECT_IS_TOP_LEVEL)
    # CMake 4.3 does not know CXX26 for MSVC: cmake/Cxx26.cmake passes /std:c++latest instead.
    if(MSVC)
        # Dependencies must see the same standard as our code.
        string(APPEND CMAKE_CXX_FLAGS " /std:c++latest /bigobj")  # /bigobj: the WebFront/stdexec translation units are large
        # WebFront requires cxx_std_23, for which CMake adds -std:c++23: cl warns (D9025) that it and /std:c++latest
        # override each other. The requirement is spelled as the standard that is already asked for.
        set(CMAKE_CXX23_STANDARD_COMPILE_OPTION -std:c++latest)
        set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION -std:c++latest)
    else()
        set(CMAKE_CXX_STANDARD 26)
    endif()
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    # No C++20 modules here; module scanning adds -fmodules-ts, which makes GCC 16 crash on stdexec (WebFront).
    set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)
include(CPM)
include(Warnings)
include(Cxx26)

add_library(SiliconForge_options INTERFACE)
siliconforge_require_cxx26(SiliconForge_options INTERFACE)
siliconforge_set_warnings(SiliconForge_options)

add_subdirectory(src)
if(PROJECT_IS_TOP_LEVEL OR SILICONFORGE_BUILD_TESTS)
    add_subdirectory(tools)
endif()

# WebFront develop at afca3498, after 1.5.1 and before 1.7.0 is released: it has the window title, the windows a page
# opens, the file dialogs, the preferences and the satellite windows. To be replaced by the tag of 1.7.0. The tests use its BDD framework (WebFront::Bdd), which needs nothing else of WebFront (tests/CMakeLists.txt).
set(SILICONFORGE_WEBFRONT_TAG afca34987bbf87127495be6a893befe9282d6749)

if(SILICONFORGE_BUILD_APP)
    # The application opens a native window (WebKitGTK, WebView2 or WKWebView) when WebFront finds the platform's
    # engine, and the system browser otherwise. -DWEBFRONT_EMBED_WEBKITGTK=OFF (or the platform's option) forces the
    # browser.
    set(WEBFRONT_AUTODETECT_NATIVE ON CACHE BOOL "Enable the native window engine of this platform when found")
    # Override with -DCPM_WebFront_SOURCE=/path/to/WebFront to work on a local checkout.
    CPMAddPackage(
        NAME WebFront
        GITHUB_REPOSITORY BareNative/WebFront
        GIT_TAG ${SILICONFORGE_WEBFRONT_TAG})
    add_subdirectory(apps/siliconforge)
elseif(PROJECT_IS_TOP_LEVEL OR SILICONFORGE_BUILD_TESTS)
    # Keep the bench available without WebFront or a window.
    add_executable(siliconforge apps/siliconforge/BenchOnlyMain.cpp)
    target_link_libraries(siliconforge PRIVATE SiliconForge::scenario SiliconForge_options)
    if(WIN32)
        target_link_libraries(siliconforge PRIVATE ws2_32)
    endif()
endif()

if(SILICONFORGE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
