cmake_minimum_required(VERSION 3.25)

project(DvexoPlayer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT MSVC)
    message(FATAL_ERROR "DVEXO Player targets MSVC on Windows only.")
endif()

option(DVEXO_BUILD_TESTS "Build unit/integration/perf tests" ON)
option(DVEXO_ASAN "Build with AddressSanitizer (Debug)" OFF)

set(DVEXO_OUT_DIR "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${DVEXO_OUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${DVEXO_OUT_DIR}")

include(cmake/dvexo.cmake)
include(cmake/mpv.cmake)

find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(xxHash CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(wil CONFIG REQUIRED)

# Libraries, in dependency order (lower layers first; no cycles).
add_subdirectory(src/common)
add_subdirectory(src/core)
add_subdirectory(src/platform)
add_subdirectory(src/dupes)
add_subdirectory(src/ocr)
add_subdirectory(src/clip)
add_subdirectory(src/imageview)
add_subdirectory(src/ui)
# Executables / DLLs
add_subdirectory(src/app)
add_subdirectory(src/worker)
add_subdirectory(shellext)

if(DVEXO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
