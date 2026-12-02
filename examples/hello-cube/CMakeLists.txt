set(hbn_hello_cube_script_output "${CMAKE_CURRENT_BINARY_DIR}/scripts")
set(hbn_hello_cube_script_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Directory.Build.props"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/HelloCube.Scripts.csproj"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/SpinScript.cs")

add_executable(hbn_example_hello_cube main.cpp example_assets.cpp)
target_link_libraries(hbn_example_hello_cube PRIVATE hbn_full hbg_app)
hbn_set_engine_warnings(hbn_example_hello_cube)
hbn_set_runtime_library(hbn_example_hello_cube)
set_target_properties(hbn_example_hello_cube PROPERTIES FOLDER "examples")

if(HBN_SCRIPTING_DOTNET_AVAILABLE AND HBN_SCRIPTING_NETHOST_DLL)
    add_custom_command(
        OUTPUT "${hbn_hello_cube_script_output}/HelloCube.Scripts.dll"
        COMMAND "${HBN_DOTNET_EXECUTABLE}" build
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/HelloCube.Scripts.csproj"
            -c Release -o "${hbn_hello_cube_script_output}" --nologo
            "-p:HBN_EXAMPLE_OBJ=${CMAKE_CURRENT_BINARY_DIR}/dotnet-obj/"
        DEPENDS ${hbn_hello_cube_script_sources}
        COMMENT "Building HelloCube managed scripts"
        VERBATIM)
    add_custom_target(hbn_hello_cube_scripts
        DEPENDS "${hbn_hello_cube_script_output}/HelloCube.Scripts.dll")
    add_dependencies(hbn_example_hello_cube hbn_hello_cube_scripts hbn_scripting_managed)
    add_custom_command(TARGET hbn_example_hello_cube POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${HBN_SCRIPTING_NETHOST_DLL}" "$<TARGET_FILE_DIR:hbn_example_hello_cube>"
        VERBATIM)
    target_compile_definitions(hbn_example_hello_cube PRIVATE
        HBN_EXAMPLE_SCRIPT_ASSEMBLY="${hbn_hello_cube_script_output}/HelloCube.Scripts.dll"
        HBN_EXAMPLE_SCRIPT_RUNTIME_CONFIG="${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.runtimeconfig.json"
        HBN_EXAMPLE_SCRIPT_BOOTSTRAP="${HBN_SCRIPTING_MANAGED_OUTPUT}/Hobi.Scripting.dll")
endif()

if(HBN_BUILD_TESTS)
    add_test(NAME hbn.example.hello_cube
        COMMAND hbn_example_hello_cube --headless --frames=3 --no-audio)
    set_tests_properties(hbn.example.hello_cube PROPERTIES
        LABELS "example"
        PASS_REGULAR_EXPRESSION "assets=1 media=2"
        TIMEOUT 30)
endif()

set(hbn_hello_cube_assets_root "${CMAKE_CURRENT_BINARY_DIR}/assets")
set(hbn_hello_cube_assets_manifest
    "${hbn_hello_cube_assets_root}/package/windows/hello_cube/1.0.0/manifest.hash")
if(TARGET parcel_serialize AND TARGET parcel_pack)
    add_executable(hbn_hello_cube_asset_pack assets/main.cpp)
    target_link_libraries(hbn_hello_cube_asset_pack PRIVATE parcel_serialize parcel_pack)
    hbn_set_engine_warnings(hbn_hello_cube_asset_pack)
    hbn_set_runtime_library(hbn_hello_cube_asset_pack)
    set_target_properties(hbn_hello_cube_asset_pack PROPERTIES FOLDER "examples")

    add_custom_command(
        OUTPUT "${hbn_hello_cube_assets_manifest}"
        COMMAND hbn_hello_cube_asset_pack "${hbn_hello_cube_assets_root}" "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        DEPENDS hbn_hello_cube_asset_pack "${CMAKE_CURRENT_SOURCE_DIR}/assets/main.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/hello-cube.rml"
        COMMENT "Packing hello-cube Parcel assets"
        VERBATIM)
    add_custom_target(hbn_hello_cube_assets DEPENDS "${hbn_hello_cube_assets_manifest}")
    add_dependencies(hbn_example_hello_cube hbn_hello_cube_assets)
    target_compile_definitions(hbn_example_hello_cube PRIVATE
        HBN_EXAMPLE_ASSETS_ROOT="${hbn_hello_cube_assets_root}/package/windows/hello_cube/1.0.0"
        HBN_EXAMPLE_PACKAGE="hello_cube")
endif()