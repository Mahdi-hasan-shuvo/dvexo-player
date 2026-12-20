find_package(doctest CONFIG REQUIRED)

# Each module adds its own test executable in tests/<kind>/<module>/tests.cmake.
# Helper: dvexo_unit_test(<name> SOURCES ... LIBS ...)
function(dvexo_unit_test name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
    add_executable(${name} "${PROJECT_SOURCE_DIR}/tests/unit/main.cpp" ${T_SOURCES})
    dvexo_target_defaults(${name})
    target_link_libraries(${name} PRIVATE doctest::doctest dvexo_common ${T_LIBS})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

dvexo_unit_test(test_common SOURCES unit/test_common.cpp)

file(GLOB _module_tests CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/unit/*/tests.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/integration/*/tests.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/perf/*/tests.cmake")
foreach(_t IN LISTS _module_tests)
    include("${_t}")
endforeach()
