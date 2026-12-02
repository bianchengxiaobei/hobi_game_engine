hbn_module_add(hbn_vfx
    MODULE_NAME vfx
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/vfx.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vfx_gpu_backend.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_asset hbn_scene
    PRIVATE_DEPS hbn_render)
