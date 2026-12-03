hbn_module_add(hbn_vegetation
    MODULE_NAME vegetation
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_density_editor.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_loader.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_mesh.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_placement.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_prototype_loader.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_render_system.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_asset
    PRIVATE_DEPS hbn_world)

if(TARGET hbn_streaming)
    target_sources(hbn_vegetation PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_streaming_provider.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_cell_renderer.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/vegetation_runtime.cpp")
    target_link_libraries(hbn_vegetation PUBLIC hbn_streaming)
    target_compile_definitions(hbn_vegetation PUBLIC HBN_VEGETATION_HAS_STREAMING=1)
endif()
