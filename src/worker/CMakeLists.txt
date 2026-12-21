# dvexo_worker_client: protocol + pipe I/O + client; linked by player.exe and worker.exe.
dvexo_library(dvexo_worker_client
    ipc_protocol.cpp
    pipe_io.cpp
    worker_client.cpp)
target_link_libraries(dvexo_worker_client PUBLIC dvexo_common nlohmann_json::nlohmann_json PRIVATE advapi32)

# worker.exe: background job host (no window).
add_executable(worker WIN32
    main.cpp
    server.cpp
    job_system.cpp
    handlers.cpp
    dupes_json.cpp)
dvexo_target_defaults(worker)
dvexo_ship_binary(worker)
dvexo_app_resources(worker DVEXO_WORKER)
target_link_libraries(worker PRIVATE dvexo_worker_client dvexo_dupes dvexo_common advapi32 shell32)
if(TARGET dvexo_framegrab)
    target_sources(worker PRIVATE mpv_frame_source.cpp seh_guard.cpp)
    target_compile_definitions(worker PRIVATE DVEXO_HAVE_FRAMEGRAB=1)
    target_link_libraries(worker PRIVATE dvexo_framegrab dvexo_imageview ole32 delayimp)
    # libmpv (~100 MB mapped) loads only when a job first decodes a frame; ping/exact scans stay small.
    target_link_options(worker PRIVATE /DELAYLOAD:libmpv-2.dll)
else()
    message(WARNING "dvexo_framegrab not available: worker.exe is built without perceptual matching")
endif()
