find_package(EnTT CONFIG REQUIRED)

hbn_module_add(hbn_world
    MODULE_NAME world
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/command_buffer.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/module_registry.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/persistent_id_index.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/system_scheduler.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)

target_link_libraries(hbn_world PUBLIC EnTT::EnTT)
