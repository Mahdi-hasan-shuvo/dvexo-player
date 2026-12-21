add_executable(player WIN32
    main.cpp
    main_window.cpp
    main_window_actions.cpp
    main_window_media.cpp
    main_window_perf.cpp
    main_window_shell.cpp
    main_window_ocr.cpp
    main_window_clip.cpp
    main_window_sections.cpp
    main_window_image.cpp
    main_window_preview.cpp
    main_window_settings.cpp
    ${DVEXO_APP_MANIFEST})
dvexo_target_defaults(player)
dvexo_ship_binary(player)
dvexo_app_resources(player)
target_compile_definitions(player PRIVATE "DVEXO_VERSION_W=L\"${PROJECT_VERSION}\"")
target_link_libraries(player PRIVATE
    dvexo_common dvexo_core dvexo_ui dvexo_platform dvexo_ocr dvexo_clip dvexo_imageview dvexo_worker_client mpv::libmpv
    dwmapi shell32 ole32 shlwapi psapi delayimp)
# libmpv (~100 MB) is loaded after the window is on screen, keeping cold start fast.
target_link_options(player PRIVATE /DELAYLOAD:libmpv-2.dll)

# Bundled fonts next to the exe.
add_custom_command(TARGET player POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/src/ui/assets/fonts" "$<TARGET_FILE_DIR:player>/fonts")
