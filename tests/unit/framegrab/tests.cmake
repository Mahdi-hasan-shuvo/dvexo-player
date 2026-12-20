# FrameGrabber unit tests. Need samples: python tools/make_samples.py (skipped otherwise).
dvexo_unit_test(test_framegrab
    SOURCES unit/framegrab/test_frame_grabber.cpp
    LIBS dvexo_framegrab)
target_compile_definitions(test_framegrab PRIVATE
    DVEXO_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/samples/generated")
