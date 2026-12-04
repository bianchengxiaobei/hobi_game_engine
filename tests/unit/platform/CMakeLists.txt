find_package(doctest CONFIG REQUIRED)
include("${doctest_DIR}/doctest.cmake")

add_executable(hbn_platform_tests test_platform.cpp)
target_link_libraries(hbn_platform_tests PRIVATE hbn_platform doctest::doctest)
hbn_set_engine_warnings(hbn_platform_tests)
hbn_set_runtime_library(hbn_platform_tests)
set_target_properties(hbn_platform_tests PROPERTIES FOLDER "tests")

doctest_discover_tests(hbn_platform_tests TEST_PREFIX "hbn.platform.")

add_executable(hbn_platform_smoke window_smoke.cpp)
target_link_libraries(hbn_platform_smoke PRIVATE hbn_platform)
hbn_set_engine_warnings(hbn_platform_smoke)
hbn_set_runtime_library(hbn_platform_smoke)
set_target_properties(hbn_platform_smoke PROPERTIES FOLDER "tests")

add_test(NAME hbn.platform.headless COMMAND hbn_platform_smoke --headless)
set_tests_properties(hbn.platform.headless PROPERTIES LABELS platform)

if(WIN32)
    target_link_libraries(hbn_platform_tests PRIVATE hbn_plugin)
    find_package(spdlog CONFIG REQUIRED)
    add_executable(hbn_sandbox_echo_child sandbox_echo_child.cpp)
    target_include_directories(hbn_sandbox_echo_child PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(hbn_sandbox_echo_child PRIVATE hbn_core spdlog::spdlog)
    hbn_set_engine_warnings(hbn_sandbox_echo_child)
    hbn_set_runtime_library(hbn_sandbox_echo_child)
    set_target_properties(hbn_sandbox_echo_child PROPERTIES FOLDER "tests" EXCLUDE_FROM_ALL TRUE)
    target_compile_definitions(hbn_platform_tests PRIVATE
        HBN_SANDBOX_ECHO_CHILD="$<TARGET_FILE:hbn_sandbox_echo_child>")
    add_dependencies(hbn_platform_tests hbn_sandbox_echo_child)

    add_executable(hbn_sandbox_shm_child sandbox_shm_child.cpp)
    target_include_directories(hbn_sandbox_shm_child PRIVATE "${PROJECT_SOURCE_DIR}/include")
    hbn_set_engine_warnings(hbn_sandbox_shm_child)
    set_target_properties(hbn_sandbox_shm_child PROPERTIES
        FOLDER "tests"
        EXCLUDE_FROM_ALL TRUE
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_definitions(hbn_platform_tests PRIVATE
        HBN_SANDBOX_SHM_CHILD="$<TARGET_FILE:hbn_sandbox_shm_child>")
    add_dependencies(hbn_platform_tests hbn_sandbox_shm_child)

    add_executable(hbn_sandbox_probe_child sandbox_probe_child.cpp)
    target_link_libraries(hbn_sandbox_probe_child PRIVATE ws2_32 advapi32 OneCoreUAP)
    hbn_set_engine_warnings(hbn_sandbox_probe_child)
    set_target_properties(hbn_sandbox_probe_child PROPERTIES
        FOLDER "tests"
        EXCLUDE_FROM_ALL TRUE
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_definitions(hbn_platform_tests PRIVATE
        HBN_SANDBOX_PROBE_CHILD="$<TARGET_FILE:hbn_sandbox_probe_child>")
    add_dependencies(hbn_platform_tests hbn_sandbox_probe_child)

    add_executable(hbn_sandbox_ipc_child sandbox_ipc_child.cpp)
    target_include_directories(hbn_sandbox_ipc_child PRIVATE "${PROJECT_SOURCE_DIR}/include")
    hbn_set_engine_warnings(hbn_sandbox_ipc_child)
    set_target_properties(hbn_sandbox_ipc_child PROPERTIES
        FOLDER "tests"
        EXCLUDE_FROM_ALL TRUE
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_definitions(hbn_platform_tests PRIVATE
        HBN_SANDBOX_IPC_CHILD="$<TARGET_FILE:hbn_sandbox_ipc_child>")
    add_dependencies(hbn_platform_tests hbn_sandbox_ipc_child)

    if(TARGET hbn_plugin_host AND TARGET hbn_hello_plugin)
        target_compile_definitions(hbn_platform_tests PRIVATE
            HBN_PLUGIN_HOST="$<TARGET_FILE:hbn_plugin_host>"
            HBN_HELLO_PLUGIN="$<TARGET_FILE:hbn_hello_plugin>")
        target_include_directories(hbn_platform_tests PRIVATE
            "${PROJECT_SOURCE_DIR}/plugins/hello")
        target_link_libraries(hbn_platform_tests PRIVATE hbn_world)
        add_dependencies(hbn_platform_tests hbn_plugin_host hbn_hello_plugin)
        if(TARGET hbn_seh_plugin)
            target_compile_definitions(hbn_platform_tests PRIVATE
                HBN_SEH_PLUGIN="$<TARGET_FILE:hbn_seh_plugin>")
            add_dependencies(hbn_platform_tests hbn_seh_plugin)
        endif()
        if(TARGET hbn_unauthorized_plugin)
            target_compile_definitions(hbn_platform_tests PRIVATE
                HBN_UNAUTHORIZED_PLUGIN="$<TARGET_FILE:hbn_unauthorized_plugin>")
            add_dependencies(hbn_platform_tests hbn_unauthorized_plugin)
        endif()
        if(TARGET hbn_detach_crash_plugin)
            target_compile_definitions(hbn_platform_tests PRIVATE
                HBN_DETACH_CRASH_PLUGIN="$<TARGET_FILE:hbn_detach_crash_plugin>")
            add_dependencies(hbn_platform_tests hbn_detach_crash_plugin)
        endif()
        if(TARGET hbn_dependency_plugin AND TARGET hbn_plugin_dependency)
            target_compile_definitions(hbn_platform_tests PRIVATE
                HBN_DEPENDENCY_PLUGIN="$<TARGET_FILE:hbn_dependency_plugin>"
                HBN_PLUGIN_DEPENDENCY_DIR="$<TARGET_FILE_DIR:hbn_plugin_dependency>")
            add_dependencies(hbn_platform_tests hbn_dependency_plugin hbn_plugin_dependency)
        endif()
    endif()

    add_test(NAME hbn.platform.window COMMAND hbn_platform_smoke --frames=2)
    set_tests_properties(hbn.platform.window PROPERTIES LABELS "platform;window")

    add_test(NAME hbn.platform.window_state COMMAND hbn_platform_smoke --state-test)
    set_tests_properties(hbn.platform.window_state PROPERTIES LABELS "platform;window")

    target_link_libraries(hbn_platform_tests PRIVATE ws2_32)
endif()
