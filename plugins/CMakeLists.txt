add_library(hbn_hello_plugin SHARED hello/hello_plugin.cpp)
target_include_directories(hbn_hello_plugin PRIVATE
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/hello")
hbn_set_engine_warnings(hbn_hello_plugin)
hbn_set_runtime_library(hbn_hello_plugin)
set_target_properties(hbn_hello_plugin PROPERTIES
    OUTPUT_NAME "hello"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_bad_api_plugin SHARED bad_api/bad_api.cpp)
target_include_directories(hbn_bad_api_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_bad_api_plugin)
hbn_set_runtime_library(hbn_bad_api_plugin)
set_target_properties(hbn_bad_api_plugin PROPERTIES
    OUTPUT_NAME "bad_api"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_dep_plugin SHARED dep/dep_plugin.cpp)
target_include_directories(hbn_dep_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_dep_plugin)
hbn_set_runtime_library(hbn_dep_plugin)
set_target_properties(hbn_dep_plugin PROPERTIES
    OUTPUT_NAME "dep"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_plugin_dependency SHARED dependency/dependency.cpp)
hbn_set_engine_warnings(hbn_plugin_dependency)
hbn_set_runtime_library(hbn_plugin_dependency)
set_target_properties(hbn_plugin_dependency PROPERTIES
    OUTPUT_NAME "sandbox_dependency"
    PREFIX ""
    FOLDER "plugins"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dependency"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dependency"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_dependency_plugin SHARED dependency_plugin/dependency_plugin.cpp)
target_include_directories(hbn_dependency_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_dependency_plugin PRIVATE hbn_plugin_dependency)
hbn_set_engine_warnings(hbn_dependency_plugin)
hbn_set_runtime_library(hbn_dependency_plugin)
set_target_properties(hbn_dependency_plugin PROPERTIES
    OUTPUT_NAME "dependency_plugin"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_crash_plugin SHARED crash/crash_plugin.cpp)
target_include_directories(hbn_crash_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_crash_plugin)
hbn_set_runtime_library(hbn_crash_plugin)
set_target_properties(hbn_crash_plugin PROPERTIES
    OUTPUT_NAME "crash"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_seh_plugin SHARED seh/seh_plugin.cpp)
target_include_directories(hbn_seh_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_seh_plugin)
hbn_set_runtime_library(hbn_seh_plugin)
set_target_properties(hbn_seh_plugin PROPERTIES
    OUTPUT_NAME "seh"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_quota_plugin SHARED quota/quota_plugin.cpp)
target_include_directories(hbn_quota_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_quota_plugin)
hbn_set_runtime_library(hbn_quota_plugin)
set_target_properties(hbn_quota_plugin PROPERTIES
    OUTPUT_NAME "quota"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_thread_plugin SHARED thread/thread_plugin.cpp)
target_include_directories(hbn_thread_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_thread_plugin PRIVATE Threads::Threads)
hbn_set_engine_warnings(hbn_thread_plugin)
hbn_set_runtime_library(hbn_thread_plugin)
set_target_properties(hbn_thread_plugin PROPERTIES
    OUTPUT_NAME "thread"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_unauthorized_plugin SHARED unauthorized/unauthorized_plugin.cpp)
target_include_directories(hbn_unauthorized_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_unauthorized_plugin)
hbn_set_runtime_library(hbn_unauthorized_plugin)
set_target_properties(hbn_unauthorized_plugin PROPERTIES
    OUTPUT_NAME "unauthorized"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_slow_plugin SHARED slow/slow_plugin.cpp)
target_include_directories(hbn_slow_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(hbn_slow_plugin PRIVATE Threads::Threads)
hbn_set_engine_warnings(hbn_slow_plugin)
hbn_set_runtime_library(hbn_slow_plugin)
set_target_properties(hbn_slow_plugin PROPERTIES
    OUTPUT_NAME "slow"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_attach_crash_plugin SHARED attach_crash/attach_crash.cpp)
target_include_directories(hbn_attach_crash_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_attach_crash_plugin)
hbn_set_runtime_library(hbn_attach_crash_plugin)
set_target_properties(hbn_attach_crash_plugin PROPERTIES
    OUTPUT_NAME "attach_crash"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

add_library(hbn_detach_crash_plugin SHARED detach_crash/detach_crash.cpp)
target_include_directories(hbn_detach_crash_plugin PRIVATE "${PROJECT_SOURCE_DIR}/include")
hbn_set_engine_warnings(hbn_detach_crash_plugin)
hbn_set_runtime_library(hbn_detach_crash_plugin)
set_target_properties(hbn_detach_crash_plugin PROPERTIES
    OUTPUT_NAME "detach_crash"
    PREFIX ""
    FOLDER "plugins"
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

if(HBN_BUILD_TESTS AND WIN32)
    if(TARGET hobi_new_game)
        add_dependencies(hobi_new_game hbn_slow_plugin)
        add_test(NAME hbn.integration.game_sandbox_plugin
            COMMAND hobi_new_game --headless --frames=3 --no-audio
                "--sandbox-plugin=$<TARGET_FILE:hbn_slow_plugin>"
                "--sandbox-plugin-root=$<TARGET_FILE_DIR:hbn_slow_plugin>")
        set_tests_properties(hbn.integration.game_sandbox_plugin PROPERTIES
            LABELS integration
            TIMEOUT 30)
    endif()
    if(TARGET hobi_editor)
        add_dependencies(hobi_editor hbn_slow_plugin)
        add_test(NAME hbn.editor.sandbox_plugin_smoke COMMAND hobi_editor
            --frames=2 --width=640 --height=360
            "--sandbox-plugin=$<TARGET_FILE:hbn_slow_plugin>"
            "--sandbox-plugin-root=$<TARGET_FILE_DIR:hbn_slow_plugin>")
        set_tests_properties(hbn.editor.sandbox_plugin_smoke PROPERTIES
            LABELS "editor;ui"
            RESOURCE_LOCK hbn_gpu
            SKIP_RETURN_CODE 77
            TIMEOUT 30)
    endif()
endif()
