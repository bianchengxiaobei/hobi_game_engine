if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/Assets")
file(WRITE "${WORK_DIR}/hobi.project.json"
    "{\"schema\":1,\"name\":\"AssetImportSmoke\",\"scene\":\"main.hbnscene\","
    "\"assets\":{\"source\":\"Assets\",\"cooked\":\"cooked\",\"database\":\"import.db\","
    "\"package\":\"AssetImportSmoke\",\"version\":\"0.1.0\"}}\n")
file(WRITE "${WORK_DIR}/Assets/a.txt" "a1\n")
file(WRITE "${WORK_DIR}/Assets/b.txt" "b1\n")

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
if(NOT schema_output MATCHES "\"asset.import\"")
    message(FATAL_ERROR "schema output is missing asset.import")
endif()

run_cli(first_output asset import --project "${WORK_DIR}" --json)
if(NOT first_output MATCHES "\"imported\":2")
    message(FATAL_ERROR "asset import did not import two sources: ${first_output}")
endif()
if(NOT EXISTS "${WORK_DIR}/Assets/a.txt.parcelmeta")
    message(FATAL_ERROR "asset import did not write source metadata")
endif()
if(NOT EXISTS "${WORK_DIR}/cooked/import_report.json")
    message(FATAL_ERROR "asset import did not write import_report.json")
endif()

file(WRITE "${WORK_DIR}/Assets/a.txt" "a2\n")
run_cli(explicit_output asset import --project "${WORK_DIR}" --source-file Assets/a.txt --json)
if(NOT explicit_output MATCHES "\"imported\":1")
    message(FATAL_ERROR "explicit source import failed: ${explicit_output}")
endif()

run_cli(preserved_output asset import --project "${WORK_DIR}" --json)
if(NOT preserved_output MATCHES "\"imported\":0")
    message(FATAL_ERROR "incremental import re-imported an up-to-date source: ${preserved_output}")
endif()
if(NOT preserved_output MATCHES "\"skipped\":2")
    message(FATAL_ERROR "explicit source import lost another record: ${preserved_output}")
endif()

file(WRITE "${WORK_DIR}/Assets/dry.txt" "dry\n")
run_cli(dry_output asset import --project "${WORK_DIR}" --dry-run --json)
if(NOT dry_output MATCHES "\"imported\":1")
    message(FATAL_ERROR "dry-run import did not process the new source: ${dry_output}")
endif()
if(EXISTS "${WORK_DIR}/Assets/dry.txt.parcelmeta")
    message(FATAL_ERROR "dry-run import wrote source metadata")
endif()

run_cli_fail(4 failure_output asset import --project "${WORK_DIR}"
    --source-file Assets/missing.txt --json)
if(NOT failure_output MATCHES "\"code\":\"asset_import_failed\"")
    message(FATAL_ERROR "missing source import did not report asset_import_failed: ${failure_output}")
endif()

message(STATUS "asset import CLI passed")
