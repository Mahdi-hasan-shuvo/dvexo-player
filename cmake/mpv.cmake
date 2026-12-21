# Imported target for the pinned LGPL libmpv (fetched by tools/fetch_deps.py).
set(DVEXO_DEPS_DIR "${PROJECT_SOURCE_DIR}/.deps" CACHE PATH "Third-party binaries")
set(_mpv "${DVEXO_DEPS_DIR}/libmpv")
if(NOT EXISTS "${_mpv}/libmpv-2.dll" OR NOT EXISTS "${_mpv}/mpv.def")
    message(FATAL_ERROR "libmpv missing. Run: python tools/fetch_deps.py")
endif()

set(_mpv_lib "${CMAKE_BINARY_DIR}/deps/mpv.lib")
if(NOT EXISTS "${_mpv_lib}" OR "${_mpv}/mpv.def" IS_NEWER_THAN "${_mpv_lib}")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/deps")
    execute_process(
        COMMAND "${CMAKE_AR}" /NOLOGO /MACHINE:X64 "/DEF:${_mpv}/mpv.def" "/OUT:${_mpv_lib}"
        RESULT_VARIABLE _r OUTPUT_QUIET)
    if(NOT _r EQUAL 0)
        message(FATAL_ERROR "lib.exe failed to create mpv.lib")
    endif()
endif()

add_library(mpv::libmpv SHARED IMPORTED GLOBAL)
set_target_properties(mpv::libmpv PROPERTIES
    IMPORTED_IMPLIB "${_mpv_lib}"
    IMPORTED_LOCATION "${_mpv}/libmpv-2.dll"
    INTERFACE_INCLUDE_DIRECTORIES "${_mpv}/include")

# Fallback Vulkan loader (vcpkg, Apache-2.0) in its own folder: loaded only when Windows has none
# (src/common/vulkan_loader.h). Never next to the exe, where it would shadow the driver's copy.
file(MAKE_DIRECTORY "${DVEXO_OUT_DIR}/vulkan")
file(COPY "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/vulkan-1.dll" DESTINATION "${DVEXO_OUT_DIR}/vulkan")

# Copy runtime into bin/ once.
file(MAKE_DIRECTORY "${DVEXO_OUT_DIR}")
if(NOT EXISTS "${DVEXO_OUT_DIR}/libmpv-2.dll")
    file(COPY "${_mpv}/libmpv-2.dll" DESTINATION "${DVEXO_OUT_DIR}")
endif()
