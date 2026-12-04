find_package(spdlog CONFIG REQUIRED)

add_subdirectory(unit/core)
if(TARGET hbn_input)
    add_subdirectory(unit/input)
endif()
add_subdirectory(unit/platform)
add_subdirectory(unit/world)
if(TARGET hbn_session)
    add_subdirectory(unit/session)
endif()
add_subdirectory(unit/render)
add_subdirectory(unit/asset)
if(TARGET hbn_asset_import)
    add_subdirectory(unit/asset_import)
endif()
if(TARGET hbn_l10n)
    add_subdirectory(unit/l10n)
endif()
if(TARGET hbn_app AND TARGET hbn_l10n)
    add_subdirectory(unit/app)
endif()
add_subdirectory(unit/scene)
if(TARGET hbn_streaming)
    add_subdirectory(unit/streaming)
endif()
if(TARGET hbn_nav)
    add_subdirectory(unit/nav)
endif()
if(TARGET hbn_ai)
    add_subdirectory(unit/ai)
endif()
if(TARGET hbn_terrain)
    add_subdirectory(unit/terrain)
endif()
if(TARGET hbn_vegetation)
    add_subdirectory(unit/vegetation)
endif()
if(TARGET hbn_water)
    add_subdirectory(unit/water)
endif()
add_subdirectory(unit/physics)
if(TARGET hbn_physics2d)
    add_subdirectory(unit/physics2d)
endif()
add_subdirectory(unit/animation)
if(TARGET hbn_anim_retarget_core)
    add_subdirectory(unit/anim_retarget)
endif()
if(TARGET hbn_anim_compress_core)
    add_subdirectory(unit/anim_compress)
endif()
add_subdirectory(unit/animator)
add_subdirectory(unit/camera)
add_subdirectory(unit/timeline)
add_subdirectory(unit/vfx)
add_subdirectory(unit/audio)
if(TARGET hbn_video)
    add_subdirectory(unit/video)
endif()
if(TARGET hbn_secondary)
    add_subdirectory(unit/secondary)
endif()
if(TARGET hbn_destruction)
    add_subdirectory(unit/destruction)
endif()
add_subdirectory(unit/ui)
add_subdirectory(unit/script)
add_subdirectory(unit/diagnostics)
if(TARGET hbn_scene AND TARGET hbn_world AND TARGET hbn_platform)
    # The headless editor document test avoids the renderer-dependent editor target.
    add_subdirectory(unit/editor_animator)
endif()
if(TARGET hbn_editor)
    add_subdirectory(unit/editor)
    find_program(HBN_EDITOR_UI_CONTRACT_DOTNET dotnet)
    if(HBN_EDITOR_UI_CONTRACT_DOTNET)
        add_test(NAME hbn.editor.csharp_ui_contract
            COMMAND "${HBN_EDITOR_UI_CONTRACT_DOTNET}" run
                --project "${PROJECT_SOURCE_DIR}/tests/managed/editor_ui_contract/EditorUiContract.csproj"
                -c Release --nologo)
        set_tests_properties(hbn.editor.csharp_ui_contract PROPERTIES LABELS editor)
    endif()
endif()
if(HBN_BUILD_PLUGIN_SAMPLES)
    add_subdirectory(unit/plugin)
endif()
add_subdirectory(fixtures)
add_subdirectory(integration)
add_subdirectory(perf)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/tools/check_l10n_coverage.py")
    add_test(NAME hbn.contract.l10n_coverage
        COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/check_l10n_coverage.py"
            --root "${PROJECT_SOURCE_DIR}")
    set_tests_properties(hbn.contract.l10n_coverage PROPERTIES LABELS contract)
endif()

add_test(NAME hbn.contract.deps_lock

    COMMAND "${CMAKE_COMMAND}"
        "-DLOCK=${PROJECT_SOURCE_DIR}/deps.lock.json"
        "-DDEPS_LOCK_MODULE=${PROJECT_SOURCE_DIR}/cmake/DepsLock.cmake"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDepsLock.cmake")
set_tests_properties(hbn.contract.deps_lock PROPERTIES LABELS contract)

add_test(NAME hbn.contract.deps_lock_rejects_empty_commit
    COMMAND "${CMAKE_COMMAND}"
        "-DLOCK=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/deps-empty-commit.json"
        "-DDEPS_LOCK_MODULE=${PROJECT_SOURCE_DIR}/cmake/DepsLock.cmake"
        "-DMODULE=timeline"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDepsLock.cmake")
set_tests_properties(hbn.contract.deps_lock_rejects_empty_commit PROPERTIES
    LABELS contract
    WILL_FAIL TRUE)

if(TARGET hbn_session)
    set(hbn_session_target TRUE)
else()
    set(hbn_session_target FALSE)
endif()

set(hbn_session_in_min FALSE)
set(hbn_session_in_full FALSE)
if(TARGET hbn_min)
    get_target_property(hbn_min_links hbn_min INTERFACE_LINK_LIBRARIES)
    if(hbn_min_links AND "hbn_session" IN_LIST hbn_min_links)
        set(hbn_session_in_min TRUE)
    endif()
endif()
if(TARGET hbn_full)
    get_target_property(hbn_full_links hbn_full INTERFACE_LINK_LIBRARIES)
    if(hbn_full_links AND "hbn_session" IN_LIST hbn_full_links)
        set(hbn_session_in_full TRUE)
    endif()
endif()

add_test(NAME hbn.contract.session_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DSESSION_ENABLED=${HBN_ENABLE_SESSION}"
        "-DSESSION_TARGET=${hbn_session_target}"
        "-DSESSION_IN_MIN=${hbn_session_in_min}"
        "-DSESSION_IN_FULL=${hbn_session_in_full}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifySessionMatrix.cmake")
set_tests_properties(hbn.contract.session_matrix PROPERTIES LABELS contract)

if(TARGET hbn_asset_import)
    set(hbn_asset_import_target TRUE)
else()
    set(hbn_asset_import_target FALSE)
endif()

set(hbn_asset_import_in_min FALSE)
if(TARGET hbn_min)
    get_target_property(hbn_min_links hbn_min INTERFACE_LINK_LIBRARIES)
    if(hbn_min_links AND "hbn_asset_import" IN_LIST hbn_min_links)
        set(hbn_asset_import_in_min TRUE)
    endif()
endif()

add_test(NAME hbn.contract.asset_import_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DASSET_IMPORT_ENABLED=${HBN_ENABLE_ASSET_IMPORT}"
        "-DASSET_IMPORT_TARGET=${hbn_asset_import_target}"
        "-DASSET_IMPORT_IN_MIN=${hbn_asset_import_in_min}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyAssetImportMatrix.cmake")
set_tests_properties(hbn.contract.asset_import_matrix PROPERTIES LABELS contract)

if(TARGET hbn_streaming)
    set(hbn_streaming_target TRUE)
else()
    set(hbn_streaming_target FALSE)
endif()
add_test(NAME hbn.contract.streaming_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DSTREAMING_ENABLED=${HBN_ENABLE_STREAMING}"
        "-DSTREAMING_TARGET=${hbn_streaming_target}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyStreamingMatrix.cmake")
set_tests_properties(hbn.contract.streaming_matrix PROPERTIES LABELS contract)

if(TARGET hbn_nav)
    set(hbn_nav_target TRUE)
else()
    set(hbn_nav_target FALSE)
endif()
add_test(NAME hbn.contract.nav_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DNAV_ENABLED=${HBN_ENABLE_NAV}"
        "-DNAV_TARGET=${hbn_nav_target}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyNavMatrix.cmake")
set_tests_properties(hbn.contract.nav_matrix PROPERTIES LABELS contract)

if(TARGET hbn_video)
    set(hbn_video_target TRUE)
else()
    set(hbn_video_target FALSE)
endif()
add_test(NAME hbn.contract.video_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DVIDEO_ENABLED=${HBN_ENABLE_VIDEO}"
        "-DVIDEO_TARGET=${hbn_video_target}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyVideoMatrix.cmake")
set_tests_properties(hbn.contract.video_matrix PROPERTIES LABELS contract)

if(TARGET hbn_ai)
    set(hbn_ai_target TRUE)
else()
    set(hbn_ai_target FALSE)
endif()
add_test(NAME hbn.contract.ai_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DAI_ENABLED=${HBN_ENABLE_AI}"
        "-DAI_TARGET=${hbn_ai_target}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyAiMatrix.cmake")
set_tests_properties(hbn.contract.ai_matrix PROPERTIES LABELS contract)

if(TARGET hbn_secondary)
    set(hbn_secondary_target TRUE)
else()
    set(hbn_secondary_target FALSE)
endif()

set(hbn_secondary_in_min FALSE)
set(hbn_secondary_in_full FALSE)
if(TARGET hbn_min)
    get_target_property(hbn_min_links hbn_min INTERFACE_LINK_LIBRARIES)
    if(hbn_min_links AND "hbn_secondary" IN_LIST hbn_min_links)
        set(hbn_secondary_in_min TRUE)
    endif()
endif()
if(TARGET hbn_full)
    get_target_property(hbn_full_links hbn_full INTERFACE_LINK_LIBRARIES)
    if(hbn_full_links AND "hbn_secondary" IN_LIST hbn_full_links)
        set(hbn_secondary_in_full TRUE)
    endif()
endif()

add_test(NAME hbn.contract.secondary_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DSECONDARY_ENABLED=${HBN_ENABLE_SECONDARY}"
        "-DSECONDARY_TARGET=${hbn_secondary_target}"
        "-DSECONDARY_IN_MIN=${hbn_secondary_in_min}"
        "-DSECONDARY_IN_FULL=${hbn_secondary_in_full}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifySecondaryMatrix.cmake")
set_tests_properties(hbn.contract.secondary_matrix PROPERTIES LABELS contract)

if(TARGET hbn_destruction)
    set(hbn_destruction_target TRUE)
else()
    set(hbn_destruction_target FALSE)
endif()

set(hbn_destruction_in_min FALSE)
set(hbn_destruction_in_full FALSE)
if(TARGET hbn_min)
    get_target_property(hbn_min_links hbn_min INTERFACE_LINK_LIBRARIES)
    if(hbn_min_links AND "hbn_destruction" IN_LIST hbn_min_links)
        set(hbn_destruction_in_min TRUE)
    endif()
endif()
if(TARGET hbn_full)
    get_target_property(hbn_full_links hbn_full INTERFACE_LINK_LIBRARIES)
    if(hbn_full_links AND "hbn_destruction" IN_LIST hbn_full_links)
        set(hbn_destruction_in_full TRUE)
    endif()
endif()

add_test(NAME hbn.contract.destruction_matrix
    COMMAND "${CMAKE_COMMAND}"
        "-DDESTRUCTION_ENABLED=${HBN_ENABLE_DESTRUCTION}"
        "-DDESTRUCTION_TARGET=${hbn_destruction_target}"
        "-DDESTRUCTION_IN_MIN=${hbn_destruction_in_min}"
        "-DDESTRUCTION_IN_FULL=${hbn_destruction_in_full}"
        "-DMODULES_MANIFEST=${HBN_MODULES_GENERATED_DIR}/modules.json"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyDestructionMatrix.cmake")
set_tests_properties(hbn.contract.destruction_matrix PROPERTIES LABELS contract)
