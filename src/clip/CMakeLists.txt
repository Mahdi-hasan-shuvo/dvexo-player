# Clip export planning (pure logic). Execution through mpv lives in the app.
dvexo_library(dvexo_clip clip_plan.cpp)
target_link_libraries(dvexo_clip PUBLIC dvexo_common)
