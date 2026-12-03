find_package(recastnavigation CONFIG REQUIRED)

hbn_module_add(hbn_nav
    MODULE_NAME nav
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/nav.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene
    PRIVATE_DEPS RecastNavigation::Recast RecastNavigation::Detour
                 RecastNavigation::DetourCrowd hbn_profile
    OPTIONAL)
