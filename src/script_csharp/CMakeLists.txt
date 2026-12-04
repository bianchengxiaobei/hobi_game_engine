find_package(flatbuffers CONFIG REQUIRED)

set(HBN_SCRIPT_SCHEMA "${CMAKE_CURRENT_SOURCE_DIR}/schema/script_property_bag.fbs")
set(HBN_SCRIPT_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(HBN_SCRIPT_GENERATED_HEADER
    "${HBN_SCRIPT_GENERATED_DIR}/script_property_bag_generated.h")
add_custom_command(
    OUTPUT "${HBN_SCRIPT_GENERATED_HEADER}"
    COMMAND $<TARGET_FILE:flatbuffers::flatc> --cpp
        -o "${HBN_SCRIPT_GENERATED_DIR}" "${HBN_SCRIPT_SCHEMA}"
    DEPENDS "${HBN_SCRIPT_SCHEMA}" flatbuffers::flatc
    COMMENT "Generating script PropertyBag FlatBuffers header"
    VERBATIM)
add_custom_target(hbn_script_generated DEPENDS "${HBN_SCRIPT_GENERATED_HEADER}")

set(HBN_SCRIPTING_DOTNET_AVAILABLE FALSE)
set(HBN_SCRIPTING_MANAGED_OUTPUT "${CMAKE_BINARY_DIR}/managed-scripting")
set(HBN_SCRIPTING_MANAGED_BOOTSTRAP
    "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll"
    "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json")
set(HBN_SCRIPTING_MANAGED_TEST
    "${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.TestScripts.dll")


set(HBN_SCRIPTING_DOTNET_AVAILABLE FALSE)
if(WIN32 AND HBN_ENABLE_SCRIPT_CSHARP)
    find_program(HBN_DOTNET_EXECUTABLE dotnet)
    set(HBN_DOTNET_HOST_PACK_DIR "" CACHE PATH "Path to Microsoft.NETCore.App.Host pack")
    if(NOT HBN_DOTNET_HOST_PACK_DIR)
        file(GLOB HBN_DOTNET_HOST_PACK_CANDIDATES
            "C:/Program Files/dotnet/packs/Microsoft.NETCore.App.Host.win-x64/*")
        if(HBN_DOTNET_HOST_PACK_CANDIDATES)
            list(SORT HBN_DOTNET_HOST_PACK_CANDIDATES)
            list(REVERSE HBN_DOTNET_HOST_PACK_CANDIDATES)
            list(GET HBN_DOTNET_HOST_PACK_CANDIDATES 0 HBN_DOTNET_HOST_PACK_LATEST)
            set(HBN_DOTNET_HOST_PACK_DIR "${HBN_DOTNET_HOST_PACK_LATEST}/runtimes/win-x64/native")
        endif()
    endif()

    find_path(HBN_NETHOST_INCLUDE_DIR nethost.h
        HINTS "${HBN_DOTNET_HOST_PACK_DIR}"
        NO_DEFAULT_PATH)
    find_library(HBN_NETHOST_LIBRARY
        NAMES nethost libnethost
        HINTS "${HBN_DOTNET_HOST_PACK_DIR}"
        NO_DEFAULT_PATH)
    find_file(HBN_NETHOST_DLL nethost.dll
        HINTS "${HBN_DOTNET_HOST_PACK_DIR}"
        NO_DEFAULT_PATH)
    if(HBN_DOTNET_EXECUTABLE AND HBN_NETHOST_INCLUDE_DIR AND HBN_NETHOST_LIBRARY AND HBN_NETHOST_DLL)
        set(HBN_SCRIPTING_DOTNET_AVAILABLE TRUE)
    else()
        message(STATUS "script integration: dotnet/nethost unavailable; C# host disabled")
    endif()
endif()

set(HBN_SCRIPTING_MANAGED_OUTPUT "${HBN_SCRIPTING_MANAGED_OUTPUT}" CACHE INTERNAL "Managed scripting output directory")
set(HBN_SCRIPTING_NETHOST_DLL "${HBN_NETHOST_DLL}" CACHE INTERNAL "nethost runtime DLL")
set(HBN_SCRIPTING_DOTNET_AVAILABLE "${HBN_SCRIPTING_DOTNET_AVAILABLE}" CACHE INTERNAL "C# scripting host available" FORCE)

if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    set(HBN_SCRIPTING_MANAGED_SOURCES
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Hobi.Scripting.csproj"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Bootstrap.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/ScriptBehaviour.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Time.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Input.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Scene.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Assets.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Audio.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/L10n.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Ui.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Physics.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Physics2D.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Character.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Character2D.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/Vfx.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting/GeneratedComponents.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting.TestScripts/Hobi.Scripting.TestScripts.csproj"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting.TestScripts/TestScripts.cs")

    add_custom_command(
        OUTPUT ${HBN_SCRIPTING_MANAGED_BOOTSTRAP} ${HBN_SCRIPTING_MANAGED_TEST}
        COMMAND "${HBN_DOTNET_EXECUTABLE}" build
            "${PROJECT_SOURCE_DIR}/managed/Hobi.Scripting.TestScripts/Hobi.Scripting.TestScripts.csproj"
            -c Release -o "${HBN_SCRIPTING_MANAGED_OUTPUT}" --nologo
        DEPENDS ${HBN_SCRIPTING_MANAGED_SOURCES}
        COMMENT "Building Hobi.Scripting managed assemblies"
        VERBATIM)
    add_custom_target(hbn_scripting_managed DEPENDS ${HBN_SCRIPTING_MANAGED_BOOTSTRAP}
        ${HBN_SCRIPTING_MANAGED_TEST})
endif()

set(HBN_EDITOR_UI_MANAGED_OUTPUT "${CMAKE_BINARY_DIR}/managed-editor")
set(HBN_EDITOR_UI_MANAGED_DLL "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.dll")
set(HBN_EDITOR_UI_MANAGED_RUNTIMECONFIG
    "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.runtimeconfig.json")
set(HBN_EDITOR_UI_HOST_MANAGED_DLL
    "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.dll")
set(HBN_EDITOR_UI_HOST_MANAGED_RUNTIMECONFIG
    "${HBN_EDITOR_UI_MANAGED_OUTPUT}/Hobi.Editor.UI.Bootstrap.runtimeconfig.json")
set(HBN_EDITOR_UI_MANAGED_AVAILABLE FALSE)
if(HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_ENABLE_EDITOR)
    set(HBN_EDITOR_UI_MANAGED_SOURCES
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI/Hobi.Editor.UI.csproj"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI/EditorUi.cs"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI.Bootstrap/Hobi.Editor.UI.Bootstrap.csproj"
        "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI.Bootstrap/Host.cs")
    add_custom_command(
        OUTPUT "${HBN_EDITOR_UI_MANAGED_DLL}" "${HBN_EDITOR_UI_MANAGED_RUNTIMECONFIG}"
            "${HBN_EDITOR_UI_HOST_MANAGED_DLL}" "${HBN_EDITOR_UI_HOST_MANAGED_RUNTIMECONFIG}"
        COMMAND "${HBN_DOTNET_EXECUTABLE}" build
            "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI/Hobi.Editor.UI.csproj"
            -c Release -o "${HBN_EDITOR_UI_MANAGED_OUTPUT}" --nologo
        COMMAND "${HBN_DOTNET_EXECUTABLE}" build
            "${PROJECT_SOURCE_DIR}/managed/Hobi.Editor.UI.Bootstrap/Hobi.Editor.UI.Bootstrap.csproj"
            -c Release -o "${HBN_EDITOR_UI_MANAGED_OUTPUT}" --nologo
        DEPENDS ${HBN_EDITOR_UI_MANAGED_SOURCES}
        COMMENT "Building Hobi.Editor.UI managed assemblies"
        VERBATIM)
    add_custom_target(hbn_editor_ui_managed DEPENDS
        "${HBN_EDITOR_UI_MANAGED_DLL}" "${HBN_EDITOR_UI_MANAGED_RUNTIMECONFIG}"
        "${HBN_EDITOR_UI_HOST_MANAGED_DLL}" "${HBN_EDITOR_UI_HOST_MANAGED_RUNTIMECONFIG}")
    set(HBN_EDITOR_UI_MANAGED_AVAILABLE TRUE)
endif()
set(HBN_EDITOR_UI_MANAGED_OUTPUT "${HBN_EDITOR_UI_MANAGED_OUTPUT}"
    CACHE INTERNAL "Editor C# UI output directory" FORCE)
set(HBN_EDITOR_UI_MANAGED_AVAILABLE "${HBN_EDITOR_UI_MANAGED_AVAILABLE}"
    CACHE INTERNAL "Editor C# UI available" FORCE)
set(HBN_NETHOST_INCLUDE_DIR "${HBN_NETHOST_INCLUDE_DIR}"
    CACHE INTERNAL "nethost include directory" FORCE)
set(HBN_NETHOST_LIBRARY "${HBN_NETHOST_LIBRARY}"
    CACHE INTERNAL "nethost library" FORCE)

set(HBN_SCRIPTING_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/property_bag.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_system.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_service.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_compiler.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_file_watcher.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/script_hot_reload.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated_components.cpp")
if(WIN32)
    list(APPEND HBN_SCRIPTING_SOURCES
        "${PROJECT_SOURCE_DIR}/src/platform/backends/dotnet_win32/script_compiler_win32.cpp")
else()
    list(APPEND HBN_SCRIPTING_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/script_compiler_stub.cpp")
endif()
if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    list(APPEND HBN_SCRIPTING_SOURCES
        "${PROJECT_SOURCE_DIR}/src/platform/backends/dotnet_win32/script_host_win32.cpp")
endif()

hbn_module_add(hbn_script_csharp
    MODULE_NAME script_csharp
    SOURCES
        ${HBN_SCRIPTING_SOURCES}
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene
    PRIVATE_DEPS hbn_profile flatbuffers::flatbuffers)

target_include_directories(hbn_script_csharp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${HBN_SCRIPT_GENERATED_DIR}")
add_dependencies(hbn_script_csharp hbn_script_generated)

if(HBN_SCRIPTING_DOTNET_AVAILABLE)
    target_include_directories(hbn_script_csharp PRIVATE
        "${HBN_NETHOST_INCLUDE_DIR}")
    target_link_libraries(hbn_script_csharp PRIVATE "${HBN_NETHOST_LIBRARY}" advapi32)
    target_compile_definitions(hbn_script_csharp PRIVATE HBN_HAS_DOTNET=1)
    add_dependencies(hbn_script_csharp hbn_scripting_managed)
endif()
