find_package(box2d CONFIG REQUIRED)

hbn_module_add(hbn_physics2d
    MODULE_NAME physics2d
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/physics2d.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene
    PRIVATE_DEPS box2d::box2d
    OPTIONAL)

target_compile_definitions(hbn_physics2d PUBLIC HBN_HAS_PHYSICS2D=1)
