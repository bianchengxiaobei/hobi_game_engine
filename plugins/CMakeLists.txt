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
