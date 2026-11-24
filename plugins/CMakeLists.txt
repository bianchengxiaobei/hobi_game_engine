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
