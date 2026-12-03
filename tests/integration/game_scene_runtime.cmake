if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()
if(NOT DEFINED GAME OR NOT EXISTS "${GAME}")
    message(FATAL_ERROR "hobi_new_game executable is missing: ${GAME}")
endif()
if(NOT DEFINED PROJECT OR NOT EXISTS "${PROJECT}/scenes/main.hbnscene")
    message(FATAL_ERROR "demo project scene is missing: ${PROJECT}")
endif()
if(NOT DEFINED PACKAGE_ROOT OR NOT EXISTS "${PACKAGE_ROOT}/manifest.bytes")
    message(FATAL_ERROR "demo package root is missing: ${PACKAGE_ROOT}")
endif()
if(NOT DEFINED SCRIPT_DIR OR NOT EXISTS "${SCRIPT_DIR}/Hobi.Scripting.runtimeconfig.json")
    message(FATAL_ERROR "script runtime is missing: ${SCRIPT_DIR}")
endif()

set(script_assembly "${PROJECT}/build/scripts/Game.Scripts.dll")
if(NOT EXISTS "${script_assembly}")
    message(FATAL_ERROR "demo script assembly is missing: ${script_assembly}")
endif()

file(MAKE_DIRECTORY "${PACKAGE_ROOT}/scenes")
file(COPY "${PROJECT}/scenes/main.hbnscene" DESTINATION "${PACKAGE_ROOT}/scenes")

function(run_scene_runtime case_name scene report)
    execute_process(
        COMMAND "${GAME}" ${ARGN} --headless --frames=3 --no-audio
            "--scene=${scene}"
            "--assets-root=${PACKAGE_ROOT}"
            --package=Demo
            "--script-assembly=${script_assembly}"
            "--script-runtime-config=${SCRIPT_DIR}/Hobi.Scripting.runtimeconfig.json"
            "--script-bootstrap=${SCRIPT_DIR}/Hobi.Scripting.dll"
            --script-expect-instances=2
            "--report-json=${report}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR
            "game scene runtime (${case_name}) failed (${result})\n${output}\n${error}")
    endif()
    if(NOT EXISTS "${report}")
        message(FATAL_ERROR "game scene runtime (${case_name}) did not write ${report}")
    endif()
    file(READ "${report}" report_text)
    if(NOT report_text MATCHES "\"runtime\": \"scene\"")
        message(FATAL_ERROR "game scene runtime (${case_name}) report has no scene runtime marker")
    endif()
    if(NOT report_text MATCHES "\"ok\": true")
        message(FATAL_ERROR "game scene runtime (${case_name}) report is not ok:\n${report_text}")
    endif()
    if(NOT report_text MATCHES "\"active\": 2")
        message(FATAL_ERROR "game scene runtime (${case_name}) did not activate 2 scripts:\n${report_text}")
    endif()
    if(NOT report_text MATCHES "\"errors\": \\[\\]")
        message(FATAL_ERROR "game scene runtime (${case_name}) report contains errors:\n${report_text}")
    endif()
endfunction()

run_scene_runtime(default_source "${PROJECT}/scenes/main.hbnscene"
    "${WORK_DIR}/game_scene_runtime_source.json")
run_scene_runtime(default_package "scenes/main.hbnscene"
    "${WORK_DIR}/game_scene_runtime_package.json")
run_scene_runtime(legacy_alias "${PROJECT}/scenes/main.hbnscene"
    "${WORK_DIR}/game_scene_runtime_alias.json" --scene-runtime)
message(STATUS "game scene runtime passed")
