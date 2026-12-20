find_package(doctest CONFIG REQUIRED)

# Unit tests: one executable, doctest auto-discovers TEST_CASEs from every file listed.
add_executable(dvexo_unit_tests unit/main.cpp unit/test_common.cpp ${DVEXO_UNIT_TEST_SOURCES})
dvexo_target_defaults(dvexo_unit_tests)
target_link_libraries(dvexo_unit_tests PRIVATE doctest::doctest dvexo_common ${DVEXO_UNIT_TEST_LIBS})
add_test(NAME unit COMMAND dvexo_unit_tests)
