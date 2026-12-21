dvexo_library(dvexo_ui
    graphics.cpp
    icons.cpp
    overlay.cpp
    sections.cpp
    settings_page.cpp
    image_view.cpp)
target_link_libraries(dvexo_ui
    PUBLIC dvexo_common dvexo_imageview WIL::WIL d2d1 dwrite dcomp
    PRIVATE d3d11 dxgi)
