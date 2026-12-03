if(NOT TARGET hbn_script_csharp OR NOT HBN_SCRIPTING_DOTNET_AVAILABLE)
    return()
endif()

find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_script_tests test_script.cpp)
target_link_libraries(hbn_script_tests PRIVATE hbn_script_csharp doctest::doctest)
target_include_directories(hbn_script_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/src/script_csharp")
target_compile_definitions(hbn_script_tests PRIVATE
    HBN_SCRIPTING_TEST_DIR="${HBN_SCRIPTING_MANAGED_OUTPUT}")
hbn_set_engine_warnings(hbn_script_tests)
hbn_set_runtime_library(hbn_script_tests)
set_target_properties(hbn_script_tests PROPERTIES FOLDER "tests")
add_dependencies(hbn_script_tests hbn_scripting_managed)
if(HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hbn_script_tests POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hbn_script_tests>"
        VERBATIM)
endif()

doctest_discover_tests(hbn_script_tests TEST_PREFIX "hbn.script.")
