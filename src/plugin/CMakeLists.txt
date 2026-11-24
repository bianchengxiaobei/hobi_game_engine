hbn_module_add(hbn_plugin
    MODULE_NAME plugin
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/foreign_component_store.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin_host.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform hbn_world)
