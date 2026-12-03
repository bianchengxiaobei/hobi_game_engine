if(NOT TARGET hbn_session)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_session_tests test_session.cpp)
target_link_libraries(hbn_session_tests PRIVATE hbn_session doctest::doctest)
hbn_set_engine_warnings(hbn_session_tests)
hbn_set_runtime_library(hbn_session_tests)
set_target_properties(hbn_session_tests PROPERTIES FOLDER "tests")
if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    target_compile_definitions(hbn_session_tests PRIVATE
        HBN_SESSION_TEST_SCRIPTING=1
        HBN_SCRIPTING_TEST_DIR="${HBN_SCRIPTING_MANAGED_OUTPUT}")
    add_dependencies(hbn_session_tests hbn_scripting_managed)
endif()
if(HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hbn_session_tests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hbn_session_tests>"
        VERBATIM)
endif()
hbn_copy_box2d_runtime(hbn_session_tests)
if(HBN_ENABLE_UI AND TARGET hbn_ui)
    target_link_libraries(hbn_session_tests PRIVATE hbn_ui)
    target_compile_definitions(hbn_session_tests PRIVATE HBN_SESSION_TEST_UI=1)
endif()
if(HBN_ENABLE_NAV AND TARGET hbn_nav)
    target_link_libraries(hbn_session_tests PRIVATE hbn_nav)
    target_compile_definitions(hbn_session_tests PRIVATE HBN_SESSION_TEST_NAV=1)
endif()
if(HBN_ENABLE_AI AND TARGET hbn_ai)
    target_link_libraries(hbn_session_tests PRIVATE hbn_ai)
    target_compile_definitions(hbn_session_tests PRIVATE HBN_SESSION_TEST_AI=1)
endif()

doctest_discover_tests(hbn_session_tests TEST_PREFIX "hbn.session.")
