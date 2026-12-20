# Frame grabbing (libmpv software render) is its own small library so that
# thumbhost.dll and worker.exe can link it without the playback controller.
include(frame_grabber.cmake OPTIONAL)

# dvexo_core: playback controller and its state (owned by the main session).
add_library(dvexo_core INTERFACE)
target_include_directories(dvexo_core INTERFACE "${PROJECT_SOURCE_DIR}/src")
