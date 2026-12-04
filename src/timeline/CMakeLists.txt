hbn_module_add(hbn_timeline
    MODULE_NAME timeline
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/timeline.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cpu_particles.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/timeline_preview.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/prefab_asset_source.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_asset hbn_scene)
