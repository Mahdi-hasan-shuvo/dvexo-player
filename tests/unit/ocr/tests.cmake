dvexo_unit_test(test_ocr
    SOURCES unit/ocr/test_ocr.cpp unit/ocr/text_render.cpp
    LIBS dvexo_ocr WIL::WIL d2d1 dwrite windowscodecs ole32)
target_compile_definitions(test_ocr PRIVATE DVEXO_SOURCE_DIR=L"${PROJECT_SOURCE_DIR}")
