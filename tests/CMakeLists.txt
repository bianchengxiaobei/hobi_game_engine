add_subdirectory(unit/core)
add_subdirectory(unit/platform)
add_subdirectory(unit/world)
add_subdirectory(unit/render)
add_subdirectory(unit/asset)
add_subdirectory(unit/scene)
add_subdirectory(unit/animation)
add_subdirectory(unit/animator)
add_subdirectory(unit/camera)
add_subdirectory(unit/timeline)
add_subdirectory(unit/diagnostics)
if(HBN_BUILD_PLUGIN_SAMPLES)
    add_subdirectory(unit/plugin)
endif()
add_subdirectory(fixtures)
add_subdirectory(integration)
add_subdirectory(perf)

add_test(NAME hbn.contract.deps_lock

    COMMAND "${CMAKE_COMMAND}"
        "-DLOCK=${PROJECT_SOURCE_DIR}/deps.lock.json"
        "-DDEPS_LOCK_MODULE=${PROJECT_SOURCE_DIR}/cmake/DepsLock.cmake"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDepsLock.cmake")
set_tests_properties(hbn.contract.deps_lock PROPERTIES LABELS contract)

add_test(NAME hbn.contract.deps_lock_rejects_empty_commit
    COMMAND "${CMAKE_COMMAND}"
        "-DLOCK=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/deps-empty-commit.json"
        "-DDEPS_LOCK_MODULE=${PROJECT_SOURCE_DIR}/cmake/DepsLock.cmake"
        "-DMODULE=timeline"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDepsLock.cmake")
set_tests_properties(hbn.contract.deps_lock_rejects_empty_commit PROPERTIES
    LABELS contract
    WILL_FAIL TRUE)
