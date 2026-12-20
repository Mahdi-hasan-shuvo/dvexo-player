# dvexo_framegrab: single-frame decode via libmpv's software renderer.
# Linked by worker.exe (duplicate finder, previews) and thumbhost.dll.
dvexo_library(dvexo_framegrab frame_grabber.cpp)
target_link_libraries(dvexo_framegrab PUBLIC mpv::libmpv dvexo_common)
