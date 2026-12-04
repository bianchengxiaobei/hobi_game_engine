if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED PROJECT_DIR OR NOT EXISTS "${PROJECT_DIR}/hobi.project.json")
    message(FATAL_ERROR "fixture project is missing: ${PROJECT_DIR}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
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

file(TO_CMAKE_PATH "${CLI}" cli_path)
file(TO_CMAKE_PATH "${WORK_DIR}" work_path)
file(TO_CMAKE_PATH "${PROJECT_DIR}" project_path)

set(toolchain "${WORK_DIR}/audit_doctor_toolchain.json")
file(WRITE "${toolchain}"
    "{\"schema\":1,\"engineVersion\":\"0.1.0\",\"buildDir\":\"${work_path}\",\"game\":\"${cli_path}\",\"packager\":\"${cli_path}\",\"editor\":\"${cli_path}\",\"renderer\":\"stub\"}\n")

set(audit_log "${WORK_DIR}/audit.jsonl")
run_cli(doctor_output project doctor --project "${PROJECT_DIR}" --toolchain "${toolchain}"
    --audit-log "${audit_log}" --json)
if(NOT doctor_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "project doctor failed: ${doctor_output}")
endif()
if(NOT doctor_output MATCHES "\"tools\"")
    message(FATAL_ERROR "project doctor is missing tool diagnostics: ${doctor_output}")
endif()
if(NOT doctor_output MATCHES "\"renderer\"")
    message(FATAL_ERROR "project doctor is missing renderer diagnostics: ${doctor_output}")
endif()
if(NOT doctor_output MATCHES "\"parcel_import\"")
    message(FATAL_ERROR "project doctor is missing Parcel importer diagnostics: ${doctor_output}")
endif()

if(NOT EXISTS "${audit_log}")
    message(FATAL_ERROR "audit log was not created")
endif()
file(READ "${audit_log}" audit_text)
if(NOT audit_text MATCHES "\"command\":\"project.doctor\"")
    message(FATAL_ERROR "audit log is missing project.doctor: ${audit_text}")
endif()
if(NOT audit_text MATCHES "\"durationMs\"")
    message(FATAL_ERROR "audit log is missing durationMs: ${audit_text}")
endif()
if(NOT audit_text MATCHES "\"cwd\"")
    message(FATAL_ERROR "audit log is missing cwd: ${audit_text}")
endif()

set(bad_toolchain "${WORK_DIR}/bad_toolchain.json")
file(WRITE "${bad_toolchain}"
    "{\"schema\":1,\"engineVersion\":\"0.1.0\",\"buildDir\":\"${work_path}\",\"game\":\"${cli_path}\",\"packager\":\"${cli_path}\",\"renderer\":\"unknown\"}\n")
run_cli_fail(7 bad_toolchain_output project doctor --project "${PROJECT_DIR}"
    --toolchain "${bad_toolchain}" --json)
if(NOT bad_toolchain_output MATCHES "toolchain_invalid")
    message(FATAL_ERROR "invalid renderer was not rejected: ${bad_toolchain_output}")
endif()

set(missing_toolchain "${WORK_DIR}/missing_packager_toolchain.json")
file(WRITE "${missing_toolchain}"
    "{\"schema\":1,\"engineVersion\":\"0.1.0\",\"buildDir\":\"${work_path}\",\"game\":\"${cli_path}\",\"packager\":\"${work_path}/missing_packager.exe\",\"renderer\":\"stub\"}\n")
run_cli_fail(4 missing_toolchain_output project doctor --project "${PROJECT_DIR}"
    --toolchain "${missing_toolchain}" --json)
if(NOT missing_toolchain_output MATCHES "packager")
    message(FATAL_ERROR "missing packager was not diagnosed: ${missing_toolchain_output}")
endif()
