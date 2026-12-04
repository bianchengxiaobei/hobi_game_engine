hbn_module_add(hbn_editor
    MODULE_NAME editor
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_animator_document.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_avatar_mask_document.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_clip_document.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_asset_browser.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_asset_drop.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_asset_import.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_variant.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_command_service.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_command_stack.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_console.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_console_batch.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_console_commands.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_entity_ops.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_hierarchy.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_inspector.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_localization.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_localization_project.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_material.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_material_extract.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_hlod_bake_panel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_pack_panel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_pie.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_plugin_panel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_prefab_panel.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_profiler.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_project.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_scene_document.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_scene_snapshot.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_settings.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_sprite_editor.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_timeline_curves.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_timeline_document.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_timeline_recording.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_timeline_preview.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_timeline_waveform.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/timeline_extensions.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_viewport.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/editor_vfx_asset.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_default_assets.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_editor_module.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_sheet.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sprite_sheet_json.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/script_build_panel.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene hbn_asset hbn_script_csharp hbn_platform hbn_diagnostics
         hbn_timeline)
target_compile_definitions(hbn_editor PRIVATE
    HBN_EDITOR_L10N_DIR="${PROJECT_SOURCE_DIR}/editor/l10n")
if(MSVC)
    target_compile_options(hbn_editor PRIVATE /bigobj)
endif()
if(TARGET hbn_l10n)
    target_link_libraries(hbn_editor PRIVATE hbn_l10n)
    target_compile_definitions(hbn_editor PRIVATE HBN_EDITOR_HAS_L10N=1)
endif()
if(TARGET hbn_asset_import)
    target_link_libraries(hbn_editor PRIVATE hbn_asset_import)
    target_compile_definitions(hbn_editor PRIVATE HBN_EDITOR_HAS_ASSET_IMPORT=1)
endif()
if(TARGET hbn_vfx)
    target_link_libraries(hbn_editor PRIVATE hbn_vfx)
    target_compile_definitions(hbn_editor PRIVATE HBN_EDITOR_HAS_VFX=1)
endif()
if(TARGET hbn_session)
    target_link_libraries(hbn_editor PRIVATE hbn_session)
    target_compile_definitions(hbn_editor PUBLIC HBN_EDITOR_HAS_SESSION=1)
endif()
if(TARGET hbn_water)
    target_sources(hbn_editor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/editor_water_panel.cpp")
    target_link_libraries(hbn_editor PRIVATE hbn_water)
    target_compile_definitions(hbn_editor PRIVATE HBN_EDITOR_HAS_WATER=1)
endif()
