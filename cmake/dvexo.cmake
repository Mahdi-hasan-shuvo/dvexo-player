# Shared compile settings for every first-party target.
function(dvexo_target_defaults target)
    target_compile_definitions(${target} PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
        _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000010)
    target_compile_options(${target} PRIVATE
        /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor /EHsc /MP
        /wd4100 # unreferenced parameter (COM/Win32 callbacks)
        $<$<CONFIG:Release,RelWithDebInfo>:/O2 /Gy /Gw>)
    if(DVEXO_ASAN)
        target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:/fsanitize=address>)
    endif()
    target_include_directories(${target} PUBLIC "${PROJECT_SOURCE_DIR}/src")
endfunction()

function(dvexo_library name)
    add_library(${name} STATIC ${ARGN})
    dvexo_target_defaults(${name})
endfunction()

# Release-size linker flags for shipped binaries.
# Icon and version details (src/app/app.rc). Pass DVEXO_WORKER for worker.exe.
function(dvexo_app_resources target)
    target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src/app/app.rc")
    target_compile_definitions(${target} PRIVATE ${ARGN} DVEXO_VER_MAJOR=${PROJECT_VERSION_MAJOR}
        DVEXO_VER_MINOR=${PROJECT_VERSION_MINOR} DVEXO_VER_PATCH=${PROJECT_VERSION_PATCH})
endfunction()

function(dvexo_ship_binary target)
    target_link_options(${target} PRIVATE $<$<CONFIG:Release,RelWithDebInfo>:/OPT:REF /OPT:ICF>)
endfunction()
