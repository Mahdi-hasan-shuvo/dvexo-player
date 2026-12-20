# Lossless clip export against generated samples (tools/make_samples.py).
dvexo_unit_test(test_clip_export
    SOURCES integration/clip/test_clip_export.cpp
    LIBS dvexo_core dvexo_framegrab)
target_compile_definitions(test_clip_export PRIVATE
    DVEXO_SAMPLES_DIR="${PROJECT_SOURCE_DIR}/tests/samples/generated")
