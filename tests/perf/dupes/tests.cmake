# Benchmark (not part of ctest): build/<preset>/bin/bench_dupes.exe [MB]
add_executable(bench_dupes "${CMAKE_CURRENT_LIST_DIR}/bench_dupes.cpp")
dvexo_target_defaults(bench_dupes)
target_link_libraries(bench_dupes PRIVATE dvexo_dupes dvexo_common)
