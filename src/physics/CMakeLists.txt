hbn_module_add(hbn_physics
    MODULE_NAME physics
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/physics.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/convex_decomposition.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene
    PRIVATE_DEPS Jolt::Jolt)
