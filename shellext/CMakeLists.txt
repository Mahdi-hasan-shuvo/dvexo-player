# thumbhost.dll: Explorer IThumbnailProvider for video files (see README.md).
# No Qt, no runtime dependency besides libmpv-2.dll, which is delay-loaded.
add_library(thumbhost SHARED
    dll_main.cpp
    thumbnail_provider.cpp
    istream_source.cpp
    registration.cpp
    mpv_loader.cpp
    thumbhost.def)
dvexo_target_defaults(thumbhost)
dvexo_ship_binary(thumbhost)
target_include_directories(thumbhost PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(thumbhost PRIVATE dvexo_framegrab ole32 shell32 advapi32 delayimp)
target_link_options(thumbhost PRIVATE /DELAYLOAD:libmpv-2.dll)
set_target_properties(thumbhost PROPERTIES OUTPUT_NAME thumbhost PREFIX "")
