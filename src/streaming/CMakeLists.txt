hbn_module_add(hbn_streaming
    MODULE_NAME streaming
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/world_partition.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_manifest.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/hlod.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/hlod_provider.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/hlod_proxy_system.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/streaming_plan.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/streaming_service.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/asset_cell_source.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/local_cell_source.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_bake.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_partition_panel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_partition_cell_editor.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_package.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/world_runtime.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_scene hbn_asset
    PRIVATE_DEPS hbn_profile
    OPTIONAL)
