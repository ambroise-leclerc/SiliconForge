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

# The translation units that instantiate a WebFront application, or the bridge, take gigabytes of memory to compile.
# Measured with GCC 16 (-O3, WebKitGTK) on the Linux job of the CI (16 GB, 3 GB of swap), 2026-12-30, after the bridge
# got a unit of its own and each type of application another (#393; a single main.cpp took 8.8 GB before):
#   ServeWindow.cpp and ServeBrowser.cpp of the application, and again for the interface specs    4.0 to 4.4 GB, 100 s each
#   Bridge.cpp, once                                                                              2.8 GB, 165 s
#   WebBridgeTests.cpp and ApplicationMcpTests.cpp of the bridge tests                            2.9 and 2.5 GB
#   every other file                                                                              under 1.2 GB
# With MSVC a unit of the application takes 5.4 GB. Compiled all at once, as Ninja does, they need more than a machine
# of 16 GB has. Two pools hold them: the units of the application go one at a time, and Bridge.cpp and the files of
# the bridge tests one at a time beside them. The rest of the build keeps every core. Two units of the application at
# once were tried on the CI (4 cores): each then took three times as long, and the build 11.8 minutes instead of 10.3.
# The other generators ignore the pools.
set(SILICONFORGE_APPLICATION_COMPILE_JOBS 1 CACHE STRING "How many units of the application (4.4 GB each with GCC, 5.4 GB with MSVC) Ninja compiles at once")
set(SILICONFORGE_HEAVY_COMPILE_JOBS 1 CACHE STRING "How many files of the bridge and of its tests (up to 3 GB each with GCC) Ninja compiles at once")
# CMake reads the variable CMAKE_JOB_POOLS only while the global property is not set: the pools a parent project or a
# command line defined there are kept.
get_property(_siliconforge_pools GLOBAL PROPERTY JOB_POOLS)
if(NOT _siliconforge_pools AND CMAKE_JOB_POOLS)
    set_property(GLOBAL PROPERTY JOB_POOLS ${CMAKE_JOB_POOLS})
endif()
set_property(GLOBAL APPEND PROPERTY JOB_POOLS siliconforge_application=${SILICONFORGE_APPLICATION_COMPILE_JOBS} siliconforge_heavy=${SILICONFORGE_HEAVY_COMPILE_JOBS})

# Puts the compilations of `target` in `pool` (siliconforge_application or siliconforge_heavy). A build that already
# puts every compilation in a pool of its own (CMAKE_JOB_POOL_COMPILE) keeps it: its limit is the one that holds.
function(siliconforge_heavy_compile target pool)
    if(NOT CMAKE_JOB_POOL_COMPILE)
        set_target_properties(${target} PROPERTIES JOB_POOL_COMPILE ${pool})
    endif()
endfunction()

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

# WebFront 1.7.0 (docs/WEBFRONT-1.7.md). The tests use its BDD framework (WebFront::Bdd), which needs nothing else of WebFront (tests/CMakeLists.txt).
set(SILICONFORGE_WEBFRONT_TAG 2c277b99124fae93f6c849b3d1ad6c471fbd8bb2)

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
