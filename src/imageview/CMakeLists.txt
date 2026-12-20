# Image viewer model: WIC decode, metadata, folder navigation, view math. The Direct2D
# view itself lives in src/ui.
dvexo_library(dvexo_imageview
    orientation.cpp
    view_math.cpp
    wic_util.cpp
    wic_decoder.cpp
    image_metadata.cpp
    folder_navigator.cpp)
target_link_libraries(dvexo_imageview PUBLIC dvexo_common PRIVATE WIL::WIL windowscodecs ole32 propsys)
