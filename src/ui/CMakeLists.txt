dvexo_library(dvexo_ui
    graphics.cpp
    icons.cpp
    overlay.cpp
    sections.cpp)
target_link_libraries(dvexo_ui
    PUBLIC dvexo_common WIL::WIL d2d1 dwrite dcomp
    PRIVATE d3d11 dxgi)
