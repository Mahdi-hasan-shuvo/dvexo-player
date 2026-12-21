dvexo_library(dvexo_common
    strings.cpp
    paths.cpp
    log.cpp
    vulkan_loader.cpp)
target_link_libraries(dvexo_common PUBLIC shell32 ole32)
