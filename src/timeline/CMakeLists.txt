hbn_module_add(hbn_timeline
    MODULE_NAME timeline
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/timeline.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_asset hbn_scene)
