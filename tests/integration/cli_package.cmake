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
if(INPUT_AVAILABLE AND (NOT DEFINED INPUT_FIXTURE OR NOT EXISTS "${INPUT_FIXTURE}"))
    message(FATAL_ERROR "INPUT_FIXTURE is required when input is available")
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

set(factory "${WORK_DIR}/factory")
file(MAKE_DIRECTORY "${factory}/assets" "${factory}/scenes")
file(WRITE "${factory}/assets/manifest.bytes" "BASE")
file(WRITE "${factory}/scenes/main.hbnscene" "{\"schema\":1}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${GAME}"
        "--assets=${factory}/assets"
        "--output=${factory}/package"
        --package=factory
        "--scene=${factory}/scenes/main.hbnscene"
        --force
    RESULT_VARIABLE package_result
    OUTPUT_VARIABLE package_output
    ERROR_VARIABLE package_error)
if(NOT package_result EQUAL 0)
    message(FATAL_ERROR "factory package failed: ${package_output}${package_error}")
endif()

run_cli(verify_output package verify --dir "${factory}/package" --json)
if(NOT verify_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "package verify failed: ${verify_output}")
endif()
if(NOT verify_output MATCHES "\"scene\":\"scenes/main.hbnscene\"")
    message(FATAL_ERROR "package verify did not report the scene: ${verify_output}")
endif()

set(screenshot "${WORK_DIR}/screenshot.bin")
set(run_report "${WORK_DIR}/run.json")
run_cli(run_output package run --dir "${factory}/package" --frames=2
    "--screenshot=${screenshot}" "--report-json=${run_report}" --json)
if(NOT run_output MATCHES "\"exitCode\":0")
    message(FATAL_ERROR "package run did not report success: ${run_output}")
endif()
if(NOT EXISTS "${screenshot}" OR NOT EXISTS "${run_report}")
    message(FATAL_ERROR "package run did not write screenshot/report")
endif()

set(package_plan "${WORK_DIR}/package-plan.jsonl")
set(package_input_report "${WORK_DIR}/package-input-report.json")
set(package_input_trace "${WORK_DIR}/package-input-trace.jsonl")
file(WRITE "${package_plan}" "{\"frame\":0,\"action\":\"Jump\",\"button\":true}\n")
run_cli(package_input_output package run --dir "${factory}/package" --frames=3
    --input-plan "${package_plan}" --input-report "${package_input_report}"
    --input-trace "${package_input_trace}" --strict-plan --json)
if(NOT package_input_output MATCHES "\"inputReport\"")
    message(FATAL_ERROR "package run did not expose the input report: ${package_input_output}")
endif()
if(NOT EXISTS "${package_input_report}" OR NOT EXISTS "${package_input_trace}")
    message(FATAL_ERROR "package run did not forward input-plan/trace")
endif()

set(project "${WORK_DIR}/Project")
file(MAKE_DIRECTORY "${project}/Assets" "${project}/scenes")
if(INPUT_AVAILABLE)
    file(MAKE_DIRECTORY "${project}/Assets/input")
    file(COPY "${INPUT_FIXTURE}" DESTINATION "${project}/Assets/input")
endif()
file(COPY "${TEMPLATE_DIR}/scripts" DESTINATION "${project}")
file(WRITE "${project}/Assets/readme.txt" "hello package\n")
file(WRITE "${project}/scenes/main.hbnscene" "{\"schema\":1}\n")
file(WRITE "${project}/base-l10n.json" "{\"hello\":\"Hello\"}\n")
set(pack_root "${project}/languages/en")
file(MAKE_DIRECTORY "${pack_root}/assets")
set(pack_locale "{\"schema\":1,\"tag\":\"en\",\"name\":\"English\",\"version\":\"1.0.0\",\"package\":\"CliPackage_en\",\"root\":\"assets\"}")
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

set(input_config "")
if(INPUT_AVAILABLE)
    set(input_config "  \"input\": {\"asset\": \"Assets/input/player.insys.json\", \"cooked\": \"cooked/input/player.insysb\"},\n")
endif()
file(WRITE "${project}/hobi.project.json" "{\n"
    "  \"schema\": 1,\n"
    "  \"name\": \"CliPackage\",\n"
    "  \"version\": \"0.1.0\",\n"
    "  \"scene\": \"scenes/main.hbnscene\",\n"
    "  \"assets\": {\n"
    "    \"source\": \"Assets\",\n"
    "    \"cooked\": \"cooked\",\n"
    "    \"database\": \"import.db\",\n"
    "    \"package\": \"CliPackage\",\n"
    "    \"version\": \"0.1.0\",\n"
    "    \"packConfig\": \"pack.json\"\n"
    "  },\n"
    "  \"scripts\": {\n"
    "    \"project\": \"scripts/Game.Scripts.csproj\",\n"
    "    \"output\": \"build/scripts\",\n"
    "    \"assembly\": \"build/scripts/Game.Scripts.dll\"\n"
    "  },\n"
    "  \"package\": {\"output\": \"build/package\"},\n"
    "${input_config}"
    "  \"parcel\": {\n"
    "    \"import\": {\"target\": \"windows\", \"jobs\": 1},\n"
    "    \"pack\": {\"config\": \"pack.json\"}\n"
    "  }\n"
    "}\n")
file(WRITE "${project}/pack.json" "{\n"
    "  \"package\": \"CliPackage\",\n"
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

run_cli(build_output package build --project "${project}"
    "--game=${GAME}" "--packager=${PACKAGER}"
    --base-l10n=base-l10n.json --languages=languages
    --default-locale=en --force --json)
if(NOT build_output MATCHES "\"package\":\"CliPackage\"")
    message(FATAL_ERROR "package build result is missing the package name: ${build_output}")
endif()
if(NOT build_output MATCHES "\"manifestHash\"")
    message(FATAL_ERROR "package build result is missing the manifest hash: ${build_output}")
endif()
if(NOT build_output MATCHES "\"built\":true")
    message(FATAL_ERROR "package build did not report a successful script build: ${build_output}")
endif()
if(NOT EXISTS "${project}/build/package/scripts/Game.Scripts.dll")
    message(FATAL_ERROR "package build did not stage the script assembly")
endif()
if(NOT EXISTS "${project}/build/package/package.json")
    message(FATAL_ERROR "package build did not write package.json")
endif()
if(NOT EXISTS "${project}/build/package/l10n.json")
    message(FATAL_ERROR "package build did not stage the base l10n.json")
endif()
if(NOT EXISTS "${project}/build/package/languages.json")
    message(FATAL_ERROR "package build did not write languages.json")
endif()
if(NOT EXISTS "${project}/build/package/languages/en/locale.json")
    message(FATAL_ERROR "package build did not stage the en language pack")
endif()
if(NOT build_output MATCHES "\"languagePacks\":1")
    message(FATAL_ERROR "package build did not count the language pack: ${build_output}")
endif()
if(NOT build_output MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "package build did not report the default locale: ${build_output}")
endif()
if(NOT build_output MATCHES "\"localizationValid\":true")
    message(FATAL_ERROR "package build did not validate localization: ${build_output}")
endif()
if(NOT EXISTS "${project}/build/package/assets/manifest.bytes")
    message(FATAL_ERROR "package build did not write the assets manifest")
endif()
if(NOT EXISTS "${project}/build/package/scenes/main.hbnscene")
    message(FATAL_ERROR "package build did not copy the scene")
endif()
if(INPUT_AVAILABLE)
    if(NOT EXISTS "${project}/cooked/input/player.insysb")
        message(FATAL_ERROR "package build did not bake the input asset")
    endif()
    if(NOT EXISTS "${project}/build/package/input/player.insysb")
        message(FATAL_ERROR "package build did not copy the baked input asset")
    endif()
    if(NOT build_output MATCHES "\"inputActions\":8")
        message(FATAL_ERROR "package build did not report baked input actions: ${build_output}")
    endif()
endif()

run_cli(project_verify_output package verify --dir "${project}/build/package" --json)
if(NOT project_verify_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "built package verification failed: ${project_verify_output}")
endif()
if(NOT project_verify_output MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "built package verification lost the default locale: ${project_verify_output}")
endif()
if(NOT project_verify_output MATCHES "\"localizationValid\":true")
    message(FATAL_ERROR "built package verification lost localization: ${project_verify_output}")
endif()
if(NOT project_verify_output MATCHES "\"languagePacks\":1")
    message(FATAL_ERROR "built package verification lost the language pack: ${project_verify_output}")
endif()
if(INPUT_AVAILABLE AND NOT project_verify_output MATCHES "\"inputValid\":true")
    message(FATAL_ERROR "built package input verification failed")
endif()

file(REMOVE "${factory}/package/scenes/main.hbnscene")
run_cli_fail(4 invalid_verify package verify --dir "${factory}/package" --json)
if(NOT invalid_verify MATCHES "package scene is missing")
    message(FATAL_ERROR "invalid package verification error mismatch: ${invalid_verify}")
endif()

message(STATUS "cli package passed: ${project}")
