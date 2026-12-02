find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_audio_tests test_audio.cpp)
target_link_libraries(hbn_audio_tests PRIVATE hbn_audio doctest::doctest)
target_compile_definitions(hbn_audio_tests PRIVATE
    HBN_AUDIO_OGG_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tone.ogg")
hbn_set_engine_warnings(hbn_audio_tests)
hbn_set_runtime_library(hbn_audio_tests)
set_target_properties(hbn_audio_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_audio_tests TEST_PREFIX "hbn.audio.")
