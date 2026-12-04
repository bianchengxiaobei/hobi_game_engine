hbn_module_add(hbn_destruction
    MODULE_NAME destruction
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/destruction.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/destruction_system.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/fracture_asset.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene hbn_asset
    PRIVATE_DEPS hbn_physics
    OPTIONAL)
