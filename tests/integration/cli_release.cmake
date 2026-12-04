if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED PACKAGER OR NOT EXISTS "${PACKAGER}")
    message(FATAL_ERROR "hbn_packager executable is missing: ${PACKAGER}")
endif()
if(NOT DEFINED GAME OR NOT EXISTS "${GAME}")
    message(FATAL_ERROR "test game executable is missing: ${GAME}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()
if(NOT DEFINED TEMPLATE_DIR OR NOT EXISTS "${TEMPLATE_DIR}/scripts/Game.Scripts.csproj")
    message(FATAL_ERROR "TEMPLATE_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

function(run_cli output_variable)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "hobi_cli failed (${result}): ${ARGN}\n${output}\n${error}")
    endif()
    set("${output_variable}" "${output}" PARENT_SCOPE)
endfunction()

function(run_cli_fail expected_exit output_variable)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(result EQUAL 0)
        message(FATAL_ERROR "hobi_cli unexpectedly succeeded: ${ARGN}\n${output}\n${error}")
    endif()
    if(NOT result EQUAL ${expected_exit})
        message(FATAL_ERROR "hobi_cli exited ${result}, expected ${expected_exit}: ${ARGN}\n${output}\n${error}")
    endif()
    set("${output_variable}" "${output}" PARENT_SCOPE)
endfunction()

set(project "${WORK_DIR}/Project")
set(release_dir "${WORK_DIR}/release")
file(MAKE_DIRECTORY "${project}/Assets" "${project}/scenes")
file(COPY "${TEMPLATE_DIR}/scripts" DESTINATION "${project}")
file(WRITE "${project}/Assets/readme.txt" "hello release\n")
file(WRITE "${project}/base-l10n.json" "{\"hello\":\"Hello\"}\n")
set(pack_root "${project}/languages/en")
file(MAKE_DIRECTORY "${pack_root}/assets")
set(pack_locale "{\"schema\":1,\"tag\":\"en\",\"name\":\"English\",\"version\":\"1.0.0\",\"package\":\"CliRelease_en\",\"root\":\"assets\"}")
set(pack_table "{\"hello\":\"Hello\"}")
set(pack_manifest "PACK_EN")
file(WRITE "${pack_root}/locale.json" "${pack_locale}")
file(WRITE "${pack_root}/l10n.json" "${pack_table}")
file(WRITE "${pack_root}/assets/manifest.bytes" "${pack_manifest}")
file(SIZE "${pack_root}/locale.json" pack_locale_size)
file(SIZE "${pack_root}/l10n.json" pack_table_size)
file(SIZE "${pack_root}/assets/manifest.bytes" pack_manifest_size)
file(SHA256 "${pack_root}/locale.json" pack_locale_hash)
file(SHA256 "${pack_root}/l10n.json" pack_table_hash)
file(SHA256 "${pack_root}/assets/manifest.bytes" pack_manifest_hash)
file(WRITE "${pack_root}/files.json"
    "{\"files\":["
    "{\"path\":\"locale.json\",\"size\":${pack_locale_size},\"sha256\":\"${pack_locale_hash}\"},"
    "{\"path\":\"l10n.json\",\"size\":${pack_table_size},\"sha256\":\"${pack_table_hash}\"},"
    "{\"path\":\"assets/manifest.bytes\",\"size\":${pack_manifest_size},\"sha256\":\"${pack_manifest_hash}\"}"
    "]}")

file(WRITE "${project}/hobi.project.json" "{\n"
    "  \"schema\": 1,\n"
    "  \"name\": \"CliRelease\",\n"
    "  \"version\": \"0.1.0\",\n"
    "  \"scene\": \"scenes/main.hbnscene\",\n"
    "  \"assets\": {\n"
    "    \"source\": \"Assets\",\n"
    "    \"cooked\": \"cooked\",\n"
    "    \"database\": \"import.db\",\n"
    "    \"package\": \"CliRelease\",\n"
    "    \"version\": \"0.1.0\",\n"
    "    \"packConfig\": \"pack.json\"\n"
    "  },\n"
    "  \"scripts\": {\n"
    "    \"project\": \"scripts/Game.Scripts.csproj\",\n"
    "    \"output\": \"build/scripts\",\n"
    "    \"assembly\": \"build/scripts/Game.Scripts.dll\"\n"
    "  },\n"
    "  \"package\": {\"output\": \"build/package\"},\n"
    "  \"parcel\": {\n"
    "    \"import\": {\"target\": \"windows\", \"jobs\": 1},\n"
    "    \"pack\": {\"config\": \"pack.json\"}\n"
    "  }\n"
    "}\n")
file(WRITE "${project}/pack.json" "{\n"
    "  \"package\": \"CliRelease\",\n"
    "  \"version\": \"0.1.0\",\n"
    "  \"target\": \"windows\",\n"
    "  \"source\": \"Assets\",\n"
    "  \"cooked\": \"cooked\",\n"
    "  \"output\": \"build\",\n"
    "  \"collectors\": [{\n"
    "    \"name\": \"main\",\n"
    "    \"type\": \"main\",\n"
    "    \"path\": \"\",\n"
    "    \"recursive\": true,\n"
    "    \"addressRule\": \"assetPath\"\n"
    "  }]\n"
    "}\n")

run_cli(scene_output scene new --project "${project}" --json)
if(NOT scene_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "scene new failed: ${scene_output}")
endif()

run_cli(release_output release
    --project "${project}"
    "--game=${GAME}"
    "--packager=${PACKAGER}"
    --version=9.9.9
    --config=Release
    --base-l10n=base-l10n.json
    --languages=languages
    --default-locale=en
    --language=en
    "--output=${release_dir}"
    --frames=2
    --zip
    --json)
if(NOT release_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "release failed: ${release_output}")
endif()
if(NOT release_output MATCHES "\"package\":\"CliRelease\"")
    message(FATAL_ERROR "release result is missing the package: ${release_output}")
endif()
if(NOT release_output MATCHES "\"version\":\"9.9.9\"")
    message(FATAL_ERROR "release result is missing the release version: ${release_output}")
endif()
if(NOT release_output MATCHES "\"manifest\"")
    message(FATAL_ERROR "release result is missing the manifest path: ${release_output}")
endif()
if(NOT release_output MATCHES "\"zip\"")
    message(FATAL_ERROR "release result is missing the zip: ${release_output}")
endif()

set(manifest "${release_dir}/release.json")
if(NOT EXISTS "${manifest}")
    message(FATAL_ERROR "release.json was not written")
endif()
file(READ "${manifest}" manifest_text)
if(NOT manifest_text MATCHES "\"ok\": true")
    message(FATAL_ERROR "release.json did not report success: ${manifest_text}")
endif()
if(NOT manifest_text MATCHES "\"fileCount\": [1-9]")
    message(FATAL_ERROR "release.json file count mismatch: ${manifest_text}")
endif()
if(NOT manifest_text MATCHES "\"sha256\"")
    message(FATAL_ERROR "release.json is missing file hashes")
endif()
if(NOT manifest_text MATCHES "\"localization\"")
    message(FATAL_ERROR "release.json is missing localization metadata")
endif()
if(NOT manifest_text MATCHES "\"defaultLocale\": \"en\"")
    message(FATAL_ERROR "release.json has the wrong default locale: ${manifest_text}")
endif()
if(NOT manifest_text MATCHES "\"languagePacks\": 1")
    message(FATAL_ERROR "release.json has the wrong language pack count: ${manifest_text}")
endif()
if(NOT manifest_text MATCHES "\"name\": \"package_run\"")
    message(FATAL_ERROR "release.json is missing the package_run stage")
endif()
if(NOT manifest_text MATCHES "\"name\": \"zip\"")
    message(FATAL_ERROR "release.json is missing the zip stage")
endif()

if(NOT EXISTS "${release_dir}/package/package.json")
    message(FATAL_ERROR "release package was not written")
endif()
if(NOT EXISTS "${release_dir}/package/l10n.json")
    message(FATAL_ERROR "release package is missing the base l10n.json")
endif()
if(NOT EXISTS "${release_dir}/package/languages/en/locale.json")
    message(FATAL_ERROR "release package is missing the en language pack")
endif()
file(READ "${release_dir}/package/package.json" release_package_text)
if(NOT release_package_text MATCHES "\"default\": \"en\"")
    message(FATAL_ERROR "release package lost the default locale: ${release_package_text}")
endif()
file(READ "${release_dir}/run.json" release_run_text)
if(NOT release_run_text MATCHES "\"language\":\"en\"")
    message(FATAL_ERROR "release package run did not receive --language: ${release_run_text}")
endif()
if(NOT release_run_text MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "release package run did not receive --default-locale: ${release_run_text}")
endif()
if(NOT EXISTS "${release_dir}/screenshot.png")
    message(FATAL_ERROR "release screenshot was not written")
endif()
set(zip "${release_dir}/CliRelease-9.9.9-win64.zip")
if(NOT EXISTS "${zip}")
    message(FATAL_ERROR "release zip was not written: ${zip}")
endif()

set(extract "${WORK_DIR}/extract")
file(MAKE_DIRECTORY "${extract}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar xf "${zip}"
    WORKING_DIRECTORY "${extract}"
    RESULT_VARIABLE extract_result
    OUTPUT_VARIABLE extract_output
    ERROR_VARIABLE extract_error)
if(NOT extract_result EQUAL 0)
    message(FATAL_ERROR "release zip extraction failed: ${extract_output}${extract_error}")
endif()
if(NOT EXISTS "${extract}/package.json" OR NOT EXISTS "${extract}/run.bat" OR
   NOT EXISTS "${extract}/l10n.json" OR NOT EXISTS "${extract}/languages/en/locale.json")
    message(FATAL_ERROR "release zip is missing package files")
endif()
file(READ "${extract}/package.json" package_text)
if(NOT package_text MATCHES "\"version\": \"9.9.9\"")
    message(FATAL_ERROR "release zip package version mismatch: ${package_text}")
endif()

file(WRITE "${project}/scenes/main.hbnscene" "{}\n")
run_cli_fail(4 release_failure release
    --project "${project}"
    "--game=${GAME}"
    "--packager=${PACKAGER}"
    --version=9.9.9
    "--output=${WORK_DIR}/failed"
    --json)
if(NOT release_failure MATCHES "\"stage\":\"project_validate\"")
    message(FATAL_ERROR "failed release did not report project_validate: ${release_failure}")
endif()
if(NOT EXISTS "${WORK_DIR}/failed/release.json")
    message(FATAL_ERROR "failed release did not preserve release.json")
endif()
