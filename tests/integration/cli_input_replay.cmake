if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(project "${WORK_DIR}/Replay")
set(plan "${WORK_DIR}/jump.jsonl")
set(report "${WORK_DIR}/input-report.json")
set(trace "${WORK_DIR}/input-trace.jsonl")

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

run_cli(project_output project new "${project}" --template minimal --json)
if(NOT project_output MATCHES "\"created\":true")
    message(FATAL_ERROR "minimal project was not created: ${project_output}")
endif()

file(WRITE "${plan}"
    "{\"frame\":10,\"player\":0,\"action\":\"Jump\",\"value\":1}\n"
    "{\"frame\":14,\"player\":0,\"action\":\"Jump\",\"value\":0}\n")

run_cli(run_output run --project "${project}" --headless --frames=20
    --input-plan "${plan}" --input-report "${report}" --input-trace "${trace}"
    --strict-plan --report-json "${WORK_DIR}/run.json" --json)
if(NOT run_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "deterministic input run failed: ${run_output}")
endif()
if(NOT EXISTS "${report}")
    message(FATAL_ERROR "input report was not written")
endif()
if(NOT EXISTS "${trace}")
    message(FATAL_ERROR "input trace was not written")
endif()

file(STRINGS "${trace}" trace_lines)
list(LENGTH trace_lines trace_count)
if(NOT trace_count EQUAL 20)
    message(FATAL_ERROR "input trace frame count mismatch: ${trace_count}")
endif()
file(READ "${trace}" trace_text)
if(NOT trace_text MATCHES "\"frame\": 10" OR NOT trace_text MATCHES "\"pressed\": true")
    message(FATAL_ERROR "input trace is missing the Jump press: ${trace_text}")
endif()
file(READ "${report}" report_text)
if(NOT report_text MATCHES "\"pressed\": 1")
    message(FATAL_ERROR "input report is missing the Jump press count: ${report_text}")
endif()

file(READ "${report}" first_report)
file(READ "${trace}" first_trace)
run_cli(second_output run --project "${project}" --headless --frames=20
    --input-plan "${plan}" --input-report "${report}" --input-trace "${trace}"
    --strict-plan --report-json "${WORK_DIR}/run.json" --json)
file(READ "${report}" second_report)
file(READ "${trace}" second_trace)
if(NOT first_report STREQUAL second_report OR NOT first_trace STREQUAL second_trace)
    message(FATAL_ERROR "fixed input run is not reproducible")
endif()
