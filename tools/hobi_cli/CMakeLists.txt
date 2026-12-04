add_executable(hobi_cli
    main.cpp
    cli.cpp
    audit.cpp
    commands_common.cpp
    commands_schema.cpp
    commands_project.cpp
    commands_scene.cpp
    commands_entity.cpp
    commands_component.cpp
    commands_batch.cpp
    commands_script.cpp
    commands_animator.cpp
    commands_run.cpp
    commands_asset.cpp
    commands_input.cpp
    commands_package.cpp
    input_plan.cpp)
target_link_libraries(hobi_cli PRIVATE
    hbn_editor hbn_script_csharp hbn_input hbn_platform parcel_assets parcel_pack
    parcel_serialize)
if(TARGET hbn_asset_import)
    target_link_libraries(hobi_cli PRIVATE hbn_asset_import)
    target_compile_definitions(hobi_cli PRIVATE HBN_CLI_HAS_ASSET_IMPORT=1)
endif()
if(TARGET insys AND TARGET insys_backend_glfw)
    target_compile_definitions(hobi_cli PRIVATE HBN_CLI_HAS_INSYS=1)
endif()
if(TARGET hbn_session)
    target_link_libraries(hobi_cli PRIVATE hbn_session)
    target_compile_definitions(hobi_cli PRIVATE HBN_CLI_HAS_SESSION=1)
endif()
target_compile_definitions(hobi_cli PRIVATE
    HBN_CLI_HAS_PARCEL_JSON=1
    "HBN_CLI_TEMPLATE_ROOT=\"${PROJECT_SOURCE_DIR}/templates\""
    "HBN_CLI_TEMPLATE_DIR=\"${PROJECT_SOURCE_DIR}/templates/game\"")
if(HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(TARGET hobi_cli POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hobi_cli>"
        VERBATIM)
endif()
hbn_copy_box2d_runtime(hobi_cli)
hbn_set_engine_warnings(hobi_cli)
hbn_set_runtime_library(hobi_cli)
set_target_properties(hobi_cli PROPERTIES FOLDER "tools")

set(hobi_cli_game "")
if(TARGET hobi_new_game)
    set(hobi_cli_game "$<TARGET_FILE:hobi_new_game>")
endif()
set(hobi_cli_packager "")
if(TARGET hbn_packager)
    set(hobi_cli_packager "$<TARGET_FILE:hbn_packager>")
endif()
set(hobi_cli_editor "")
if(TARGET hobi_editor)
    set(hobi_cli_editor "$<TARGET_FILE:hobi_editor>")
endif()
set(hobi_cli_scripting_bootstrap "")
set(hobi_cli_scripting_runtime_config "")
if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    set(hobi_cli_scripting_bootstrap
        "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll")
    set(hobi_cli_scripting_runtime_config
        "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json")
endif()
if(TARGET ecs_core)
    set(hobi_cli_renderer "ecs")
elseif(TARGET hbg_app)
    set(hobi_cli_renderer "hdrp")
else()
    set(hobi_cli_renderer "stub")
endif()

add_custom_command(TARGET hobi_cli POST_BUILD
    COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT=$<TARGET_FILE_DIR:hobi_cli>/hobi_toolchain.json"
        "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DGAME=${hobi_cli_game}"
        "-DPACKAGER=${hobi_cli_packager}"
        "-DEDITOR=${hobi_cli_editor}"
        "-DSCRIPTING_BOOTSTRAP=${hobi_cli_scripting_bootstrap}"
        "-DSCRIPTING_RUNTIME_CONFIG=${hobi_cli_scripting_runtime_config}"
        "-DRENDERER=${hobi_cli_renderer}"
        "-DENGINE_VERSION=${PROJECT_VERSION}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/write_toolchain.cmake"
    COMMENT "Writing hobi_toolchain.json"
    VERBATIM)
