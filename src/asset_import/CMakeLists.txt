hbn_module_add(hbn_asset_import
    MODULE_NAME asset_import
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import_meta.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)
