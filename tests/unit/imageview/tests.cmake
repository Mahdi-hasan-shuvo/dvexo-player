dvexo_unit_test(test_imageview
    SOURCES unit/imageview/test_view_math.cpp unit/imageview/test_wic.cpp unit/imageview/test_folder.cpp
            unit/imageview/image_writer.cpp
    LIBS dvexo_imageview WIL::WIL windowscodecs ole32)
