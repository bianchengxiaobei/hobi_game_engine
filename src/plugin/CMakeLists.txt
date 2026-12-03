hbn_module_add(hbn_plugin
    MODULE_NAME plugin
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/foreign_component_store.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin_host.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin_library_cache.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin_manager.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin_manifest.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sandbox_host_controller.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sandbox_host_process.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sandbox_path.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sandbox_plugin_runtime.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform hbn_world)

if(WIN32)
    add_executable(hbn_plugin_host hbn_plugin_host_main.cpp)
    target_link_libraries(hbn_plugin_host PRIVATE hbn_plugin hbn_platform)
    hbn_set_engine_warnings(hbn_plugin_host)
    hbn_set_runtime_library(hbn_plugin_host)
    set_target_properties(hbn_plugin_host PROPERTIES FOLDER "plugins")
endif()
