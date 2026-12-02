find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_l10n_tests test_l10n.cpp)
target_link_libraries(hbn_l10n_tests PRIVATE hbn_l10n doctest::doctest)
hbn_set_engine_warnings(hbn_l10n_tests)
hbn_set_runtime_library(hbn_l10n_tests)
set_target_properties(hbn_l10n_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_l10n_tests TEST_PREFIX "hbn.l10n.")