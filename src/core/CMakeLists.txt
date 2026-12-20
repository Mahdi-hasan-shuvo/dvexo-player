# Frame grabbing (libmpv software render) is its own small library so that
# thumbhost.dll and worker.exe can link it without the playback controller.
include(frame_grabber.cmake OPTIONAL)

# dvexo_core: playback controller and its persistent state.
dvexo_library(dvexo_core
    mpv_player.cpp
    playlist.cpp
    media_store.cpp
    settings.cpp
    shortcuts.cpp
    clip_export.cpp)
target_link_libraries(dvexo_core
    PUBLIC dvexo_common
    PRIVATE mpv::libmpv unofficial::sqlite3::sqlite3 nlohmann_json::nlohmann_json)
