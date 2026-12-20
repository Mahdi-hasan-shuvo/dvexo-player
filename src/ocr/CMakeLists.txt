# OCR: Windows.Media.Ocr backend (C++/WinRT, private to ocr_service.cpp) + Tesseract stub.
dvexo_library(dvexo_ocr
    ocr_result.cpp
    ocr_languages.cpp
    ocr_image.cpp
    ocr_service.cpp
    tesseract_backend.cpp)
target_link_libraries(dvexo_ocr PUBLIC dvexo_common PRIVATE windowsapp ole32)
