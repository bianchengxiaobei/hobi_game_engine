hbn_module_add(hbn_terrain
    MODULE_NAME terrain
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_atlas.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_chunk.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_editor.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_height_sampler.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_service.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_loader.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_render.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_render_system.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_asset hbn_world hbn_scene)
