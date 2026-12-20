dvexo_unit_test(test_platform
    SOURCES
        unit/platform/test_file_types.cpp
        unit/platform/test_single_instance.cpp
        unit/platform/test_associations.cpp
        unit/platform/test_crash_handler.cpp
        unit/platform/test_shell.cpp
        unit/platform/test_taskbar.cpp
    LIBS dvexo_platform)
# test_file_types reads installer/file_types.txt to check it matches file_types.h.
target_compile_definitions(test_platform PRIVATE DVEXO_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# Embed the app manifest so the test binary runs with the same settings as player.exe.
target_sources(test_platform PRIVATE "${PROJECT_SOURCE_DIR}/src/platform/app.manifest")
# test_file_types includes shellext/thumbhost_ids.h (header-only constants, no link dependency).
target_include_directories(test_platform PRIVATE "${PROJECT_SOURCE_DIR}")
