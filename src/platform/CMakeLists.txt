dvexo_library(dvexo_platform
    file_types.cpp
    single_instance.cpp
    associations.cpp
    smtc.cpp
    taskbar.cpp
    jump_list.cpp
    shell.cpp
    crash_handler.cpp
    dpi.cpp)
target_link_libraries(dvexo_platform
    PUBLIC dvexo_common
    PRIVATE WIL::WIL
    # windowsapp: C++/WinRT activation (SMTC). dbghelp is loaded at runtime from System32.
    INTERFACE shell32 ole32 shlwapi user32 gdi32 advapi32 windowsapp)

# Executables add this to their sources so MSVC embeds it (DPI, long paths, UTF-8, segment heap).
set(DVEXO_APP_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/app.manifest" PARENT_SCOPE)
