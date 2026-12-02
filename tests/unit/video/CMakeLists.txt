if(NOT TARGET hbn_video)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_video_tests test_video.cpp)
target_link_libraries(hbn_video_tests PRIVATE hbn_video doctest::doctest)
target_compile_definitions(hbn_video_tests PRIVATE
    HBN_VIDEO_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/video")
if(HBN_FFMPEG_DLL_DIR)
    add_custom_command(TARGET hbn_video_tests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${HBN_FFMPEG_DLL_DIR}" "$<TARGET_FILE_DIR:hbn_video_tests>")
endif()
hbn_set_engine_warnings(hbn_video_tests)
hbn_set_runtime_library(hbn_video_tests)
set_target_properties(hbn_video_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_video_tests TEST_PREFIX "hbn.video.")
