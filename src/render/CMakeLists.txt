hbn_module_add(hbn_render
    MODULE_NAME render
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/transform.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/lod_system.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ecs_bridge.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/debug_draw.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/debug_draw_pass.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/dynamic_mesh_sink.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/terrain_splat_sink.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/frame_capture.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/gpu_marker.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_device.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_submit.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui_renderer.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_overlay.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform hbn_world hbn_asset
    PRIVATE_DEPS hbn_profile)

if(HBN_ENABLE_FSR2)
    target_compile_definitions(hbn_render PRIVATE HBN_ENABLE_FSR2=1)
endif()
if(HBN_ENABLE_DLSS)
    target_compile_definitions(hbn_render PRIVATE HBN_ENABLE_DLSS=1)
endif()
if(HBN_ENABLE_VIRTUAL_TEXTURE)
    target_compile_definitions(hbn_render PRIVATE HBN_ENABLE_VIRTUAL_TEXTURE=1)
endif()
