find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_editor_animator_document_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/../editor/test_editor_animator_document.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../editor/test_editor_avatar_mask_document.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../editor/test_editor_clip_document.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_animator_document.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_avatar_mask_document.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/editor_clip_document.cpp")
target_include_directories(hbn_editor_animator_document_tests PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_editor_animator_document_tests PRIVATE
    hbn_scene hbn_world hbn_platform doctest::doctest)
if(TARGET parcel_assets)
    target_link_libraries(hbn_editor_animator_document_tests PRIVATE parcel_assets)
    target_compile_definitions(hbn_editor_animator_document_tests PRIVATE
        HBN_EDITOR_HAS_PARCEL_JSON=1)
endif()
hbn_set_engine_warnings(hbn_editor_animator_document_tests)
hbn_set_runtime_library(hbn_editor_animator_document_tests)
set_target_properties(hbn_editor_animator_document_tests PROPERTIES FOLDER "tests")
doctest_discover_tests(hbn_editor_animator_document_tests TEST_PREFIX "hbn.editor.")
