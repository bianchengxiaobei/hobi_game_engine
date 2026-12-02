find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_ai_tests test_ai.cpp)
target_link_libraries(hbn_ai_tests PRIVATE hbn_ai hbn_scene hbn_world hbn_core
                                          doctest::doctest)
hbn_set_engine_warnings(hbn_ai_tests)
if(TARGET parcel_assets)
    target_compile_definitions(hbn_ai_tests PRIVATE HBN_AI_TEST_HAS_PARCEL_JSON=1)
endif()
hbn_set_runtime_library(hbn_ai_tests)
set_target_properties(hbn_ai_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_ai_tests TEST_PREFIX "hbn.ai.")
