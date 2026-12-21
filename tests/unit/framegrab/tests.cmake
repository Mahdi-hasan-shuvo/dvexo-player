# FrameGrabber unit tests. Need samples: python tools/make_samples.py (skipped otherwise).
dvexo_unit_test(test_framegrab
    SOURCES unit/framegrab/test_frame_grabber.cpp
    LIBS dvexo_framegrab)
# Delay-load libmpv as the shipped programs do, so ensure_vulkan_loader() runs before it.
target_link_libraries(test_framegrab PRIVATE delayimp)
target_link_options(test_framegrab PRIVATE /DELAYLOAD:libmpv-2.dll)
# The same tests on the Vulkan loader we ship for PCs that have none.
add_test(NAME test_framegrab_bundled_vulkan COMMAND test_framegrab)
set_tests_properties(test_framegrab_bundled_vulkan PROPERTIES ENVIRONMENT "DVEXO_BUNDLED_VULKAN=1")
target_compile_definitions(test_framegrab PRIVATE
    DVEXO_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/samples/generated")
