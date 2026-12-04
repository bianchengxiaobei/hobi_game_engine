hbn_module_add(hbn_asset
    MODULE_NAME asset
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_variant.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_reload.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/language_pack.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/render_assets.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/texture_residency.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform
    PRIVATE_DEPS hbn_profile)
