hbn_module_add(hbn_session
    MODULE_NAME session
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/runtime.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/script_runtime_bindings.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS
        hbn_core
        hbn_world
        hbn_platform
        hbn_asset
        hbn_scene
        hbn_render
        hbn_physics
        hbn_camera
        hbn_animation
        hbn_script_csharp)

target_link_libraries(hbn_session PUBLIC hbn_app)

if(TARGET hbn_l10n)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_LOCALIZATION=1)
endif()

if(TARGET hbn_physics2d)
    target_link_libraries(hbn_session PRIVATE hbn_physics2d)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_PHYSICS2D=1)
endif()
if(HBN_ENABLE_AUDIO AND TARGET hbn_audio)
    target_link_libraries(hbn_session PRIVATE hbn_audio)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_AUDIO=1)
endif()
if(TARGET hbn_timeline)
    target_link_libraries(hbn_session PRIVATE hbn_timeline)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_TIMELINE=1)
endif()
if(HBN_ENABLE_UI AND TARGET hbn_ui)
    target_link_libraries(hbn_session PRIVATE hbn_ui)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_UI=1)
endif()
if(HBN_ENABLE_VFX AND TARGET hbn_vfx)
    target_link_libraries(hbn_session PRIVATE hbn_vfx)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_VFX=1)
endif()
if(TARGET hbn_nav)
    target_link_libraries(hbn_session PRIVATE hbn_nav)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_NAV=1)
endif()
if(TARGET hbn_ai)
    target_link_libraries(hbn_session PRIVATE hbn_ai)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_AI=1)
endif()
if(TARGET hbn_streaming)
    target_link_libraries(hbn_session PRIVATE hbn_streaming)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_STREAMING=1)
endif()
if(HBN_ENABLE_VEGETATION AND TARGET hbn_vegetation AND TARGET hbn_streaming)
    target_link_libraries(hbn_session PRIVATE hbn_vegetation)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_VEGETATION=1)
endif()
if(TARGET hbn_terrain AND TARGET hbn_streaming)
    target_link_libraries(hbn_session PRIVATE hbn_terrain)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_TERRAIN=1)
endif()
if(HBN_ENABLE_WATER AND TARGET hbn_water AND TARGET hbn_streaming)
    target_link_libraries(hbn_session PRIVATE hbn_water)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_WATER=1)
endif()
if(TARGET hbn_secondary)
    target_link_libraries(hbn_session PRIVATE hbn_secondary)
    target_compile_definitions(hbn_session PRIVATE HBN_SESSION_HAS_SECONDARY=1)
endif()