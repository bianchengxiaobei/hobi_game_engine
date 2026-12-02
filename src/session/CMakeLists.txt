hbn_module_add(hbn_session
    MODULE_NAME session
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/runtime.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS
        hbn_core
        hbn_world
        hbn_platform
        hbn_asset
        hbn_scene
        hbn_render
        hbn_physics
        hbn_camera
        hbn_animation
        hbn_script_csharp)

target_link_libraries(hbn_session PUBLIC hbn_app)
