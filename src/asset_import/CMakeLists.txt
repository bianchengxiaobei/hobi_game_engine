hbn_module_add(hbn_asset_import
    MODULE_NAME asset_import
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_catalog.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_dependency_graph.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import_job.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import_meta.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import_run.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_import_rules.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_pack.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)
