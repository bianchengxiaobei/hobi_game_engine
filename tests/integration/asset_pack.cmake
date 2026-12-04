if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/Assets")
file(WRITE "${WORK_DIR}/hobi.project.json"
    "{\"schema\":1,\"name\":\"AssetPackSmoke\",\"scene\":\"main.hbnscene\","
    "\"assets\":{\"source\":\"Assets\",\"cooked\":\"cooked\",\"database\":\"import.db\","
    "\"package\":\"AssetPackSmoke\",\"version\":\"0.1.0\",\"packConfig\":\"pack.json\"}}\n")
file(WRITE "${WORK_DIR}/pack.json"
    "{\"package\":\"AssetPackSmoke\",\"version\":\"0.1.0\",\"target\":\"windows\","
    "\"source\":\"Assets\",\"cooked\":\"cooked\",\"output\":\"build\",\"compression\":\"lz4\","
    "\"collectors\":[{\"name\":\"main\",\"type\":\"main\",\"path\":\"\","
    "\"recursive\":true,\"addressRule\":\"assetPath\"}]}\n")
file(WRITE "${WORK_DIR}/Assets/a.txt" "a1\n")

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
        message(FATAL_ERROR "hobi_cli exited ${result}, expected ${expected_exit}: ${ARGN}")
    endif()
    set("${output_variable}" "${output}" PARENT_SCOPE)
endfunction()

run_cli(schema_output schema --json)
if(NOT schema_output MATCHES "\"asset.pack\"" OR
   NOT schema_output MATCHES "\"asset.verify\"" OR
   NOT schema_output MATCHES "\"asset.sync\"")
    message(FATAL_ERROR "schema output is missing asset pack/verify/sync: ${schema_output}")
endif()

run_cli(import_output asset import --project "${WORK_DIR}" --force --json)
if(NOT import_output MATCHES "\"imported\":1")
    message(FATAL_ERROR "asset import did not import the source: ${import_output}")
endif()

run_cli(pack_output asset pack --project "${WORK_DIR}" --verify-output --json)
if(NOT pack_output MATCHES "\"outputVerified\":true")
    message(FATAL_ERROR "asset pack did not verify the output: ${pack_output}")
endif()
if(NOT pack_output MATCHES "\"assetCount\":1")
    message(FATAL_ERROR "asset pack reported an unexpected asset count: ${pack_output}")
endif()
if(NOT pack_output MATCHES "\"bundleCount\":")
    message(FATAL_ERROR "asset pack did not report bundle count: ${pack_output}")
endif()

run_cli(compression_output asset pack --project "${WORK_DIR}" --compression none --json)
if(NOT compression_output MATCHES "\"compression\":\"none\"")
    message(FATAL_ERROR "asset pack did not apply the compression override: ${compression_output}")
endif()

set(package_dir "${WORK_DIR}/build/windows/AssetPackSmoke/0.1.0")
if(NOT EXISTS "${package_dir}/manifest.bytes")
    message(FATAL_ERROR "asset pack did not write manifest.bytes")
endif()
if(NOT EXISTS "${package_dir}/asset_catalog.json")
    message(FATAL_ERROR "asset pack did not write asset_catalog.json")
endif()
file(READ "${package_dir}/asset_catalog.json" asset_catalog)
if(NOT asset_catalog MATCHES "\"schema\": 1" OR
   NOT asset_catalog MATCHES "\"name\": \"default\"")
    message(FATAL_ERROR "asset_catalog.json has an unexpected schema: ${asset_catalog}")
endif()

run_cli(verify_output asset verify --root "${package_dir}" --json)
if(NOT verify_output MATCHES "\"catalogVerified\":true")
    message(FATAL_ERROR "asset verify did not verify the catalog: ${verify_output}")
endif()

file(WRITE "${WORK_DIR}/Assets/a.txt" "a2\n")
run_cli(sync_output asset sync --project "${WORK_DIR}" --json)
if(NOT sync_output MATCHES "\"imported\":1")
    message(FATAL_ERROR "asset sync did not import the changed source: ${sync_output}")
endif()
if(NOT sync_output MATCHES "\"verifyExecuted\":true")
    message(FATAL_ERROR "asset sync did not verify the package: ${sync_output}")
endif()
if(NOT sync_output MATCHES "\"assetCount\":1")
    message(FATAL_ERROR "asset sync reported an unexpected asset count: ${sync_output}")
endif()

run_cli_fail(4 pack_failure asset pack --project "${WORK_DIR}"
    --config missing-pack.json --json)
if(NOT pack_failure MATCHES "\"code\":\"asset_pack_failed\"")
    message(FATAL_ERROR "missing pack config did not report asset_pack_failed: ${pack_failure}")
endif()

file(GLOB bundles "${package_dir}/bundles/*")
if(NOT bundles)
    message(FATAL_ERROR "asset pack wrote no bundles")
endif()
foreach(bundle IN LISTS bundles)
    file(APPEND "${bundle}" "corrupt")
endforeach()
run_cli_fail(4 verify_failure asset verify --root "${package_dir}" --json)
if(NOT verify_failure MATCHES "\"code\":\"asset_verify_failed\"")
    message(FATAL_ERROR "corrupted bundle did not report asset_verify_failed: ${verify_failure}")
endif()

message(STATUS "asset pack CLI passed")
