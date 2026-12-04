find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_diagnostics_tests test_diagnostics.cpp test_cvar.cpp test_console.cpp test_debug_cvars.cpp)
target_link_libraries(hbn_diagnostics_tests PRIVATE hbn_diagnostics doctest::doctest)
hbn_set_engine_warnings(hbn_diagnostics_tests)
hbn_set_runtime_library(hbn_diagnostics_tests)
set_target_properties(hbn_diagnostics_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_diagnostics_tests TEST_PREFIX "hbn.diagnostics.")

if(WIN32)
    add_executable(hbn_diagnostics_crash_smoke crash_smoke.cpp)
    target_link_libraries(hbn_diagnostics_crash_smoke PRIVATE hbn_diagnostics)
    hbn_set_engine_warnings(hbn_diagnostics_crash_smoke)
    hbn_set_runtime_library(hbn_diagnostics_crash_smoke)
    set_target_properties(hbn_diagnostics_crash_smoke PROPERTIES FOLDER "tests")

    add_test(NAME hbn.diagnostics.crash_dump
        COMMAND "${CMAKE_COMMAND}"
            "-DSMOKE=$<TARGET_FILE:hbn_diagnostics_crash_smoke>"
            "-DCRASH_DIR=${CMAKE_CURRENT_BINARY_DIR}/crash-dump-test"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/RunCrashDumpTest.cmake")
    set_tests_properties(hbn.diagnostics.crash_dump PROPERTIES LABELS "diagnostics;crash")
endif()

