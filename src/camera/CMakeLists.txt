hbn_module_add(hbn_camera
    MODULE_NAME camera
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/camera.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world)
