if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli is missing: ${CLI}")
endif()
if(NOT DEFINED PROJECT OR NOT EXISTS "${PROJECT}/hobi.project.json")
    message(FATAL_ERROR "csharp-slice project is missing: ${PROJECT}")
endif()
file(MAKE_DIRECTORY "${WORK_DIR}")
set(report "${WORK_DIR}/run.json")
set(shot "${WORK_DIR}/run.png")

execute_process(
    COMMAND "${CLI}" script build --project "${PROJECT}" --json
    RESULT_VARIABLE build_result OUTPUT_VARIABLE build_output ERROR_VARIABLE build_error)
if(NOT build_result EQUAL 0)
    message(FATAL_ERROR "csharp-slice script build failed (${build_result})\n${build_output}\n${build_error}")
endif()

execute_process(
    COMMAND "${CLI}" run --project "${PROJECT}" --headless --frames=3
        "--report-json=${report}" --json
    RESULT_VARIABLE run_result OUTPUT_VARIABLE run_output ERROR_VARIABLE run_error)
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "csharp-slice headless run failed (${run_result})\n${run_output}\n${run_error}")
endif()
if(NOT EXISTS "${report}")
    message(FATAL_ERROR "csharp-slice run report is missing: ${report}")
endif()
file(READ "${report}" report_text)
if(NOT report_text MATCHES "\"ok\": true")
    message(FATAL_ERROR "csharp-slice run report is not ok:\n${report_text}")
endif()
execute_process(
    COMMAND "${CLI}" run --project "${PROJECT}" --window --frames=2
        "--screenshot=${shot}" "--report-json=${WORK_DIR}/screenshot.json" --json
    RESULT_VARIABLE shot_result OUTPUT_VARIABLE shot_output ERROR_VARIABLE shot_error)
if(NOT shot_result EQUAL 0)
    message(FATAL_ERROR "csharp-slice screenshot run failed (${shot_result})\n${shot_output}\n${shot_error}")
endif()
if(NOT EXISTS "${shot}")
    message(FATAL_ERROR "csharp-slice screenshot is missing: ${shot}")
endif()
file(SIZE "${shot}" shot_size)
if(shot_size LESS 1)
    message(FATAL_ERROR "csharp-slice screenshot is empty: ${shot}")
endif()
message(STATUS "csharp-slice demo passed")
