hbn_module_add(hbn_scene
    MODULE_NAME scene
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_loader.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_settings.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_format.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_writer.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/prefab.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/scene_resolve.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_resolve.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_geometry.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_skin.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_mask.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_alpha_contour.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_collision.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/planar_light_geometry.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/planar_light_resolve.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_sync.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_settings.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/camera_pipeline.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/occlusion_query.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/animator.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/animator_controller.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/animator_controller_json.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/avatar_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/animatable_properties.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform hbn_world hbn_asset hbn_animation hbn_camera
    PRIVATE_DEPS hbn_render)

if(MSVC)
    target_compile_options(hbn_scene PRIVATE /bigobj)
endif()
