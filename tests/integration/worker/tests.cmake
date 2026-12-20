# Integration: spawns the real worker.exe from the build's bin/ folder.
dvexo_unit_test(test_worker_integration
    SOURCES integration/worker/test_worker.cpp
    LIBS dvexo_worker_client dvexo_dupes)
add_dependencies(test_worker_integration worker)
target_compile_definitions(test_worker_integration PRIVATE
    DVEXO_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/samples/generated")
