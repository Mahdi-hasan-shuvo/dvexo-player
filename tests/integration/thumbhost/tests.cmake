# thumbhost.dll integration test: loads the DLL directly (no registry), drives
# IInitializeWithStream + IThumbnailProvider like Explorer's surrogate does.
dvexo_unit_test(test_thumbhost
    SOURCES integration/thumbhost/test_thumbhost.cpp
    LIBS ole32 shlwapi)
add_dependencies(test_thumbhost thumbhost)
target_compile_definitions(test_thumbhost PRIVATE
    DVEXO_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/samples/generated")
target_include_directories(test_thumbhost PRIVATE "${PROJECT_SOURCE_DIR}/shellext")
