hbn_module_add(hbn_water
    MODULE_NAME water
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/water_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/water_loader.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/water_mesh.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/water_system.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_asset hbn_world hbn_scene)

if(TARGET hbn_streaming)
    target_sources(hbn_water PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/water_cell_provider.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/water_runtime.cpp")
    target_link_libraries(hbn_water PUBLIC hbn_streaming)
    target_compile_definitions(hbn_water PUBLIC HBN_WATER_HAS_STREAMING=1)
endif()
