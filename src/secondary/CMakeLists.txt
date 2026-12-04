hbn_module_add(hbn_secondary
    MODULE_NAME secondary
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/secondary.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/cloth_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/soft_body.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/soft_body_system.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/spring_bone.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/spring_bone_system.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene hbn_animation hbn_asset
    PRIVATE_DEPS hbn_physics
    OPTIONAL)
