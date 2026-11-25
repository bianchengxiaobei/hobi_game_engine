hbn_module_add(hbn_render
    MODULE_NAME render
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/transform.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ecs_bridge.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_device.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_submit.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform hbn_world)
