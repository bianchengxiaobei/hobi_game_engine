if(NOT DEFINED EDITOR OR NOT EXISTS "${EDITOR}")
    message(FATAL_ERROR "hobi_editor executable is missing: ${EDITOR}")
endif()
if(NOT DEFINED PROJECT_DIR OR NOT EXISTS "${PROJECT_DIR}/hobi.project.json")
    message(FATAL_ERROR "editor project fixture is missing: ${PROJECT_DIR}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

execute_process(
    COMMAND "${EDITOR}" --project "${PROJECT_DIR}" --frames=1 --width=640 --height=360
        --no-plugins
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
if(result EQUAL 77)
    message(STATUS "editor project smoke skipped: window unavailable")
    return()
endif()
if(NOT result EQUAL 0)
    message(FATAL_ERROR "editor project smoke failed (${result}):\n${output}\n${error}")
endif()

set(log "${output}\n${error}")
if(NOT log MATCHES "editor project loaded:")
    message(FATAL_ERROR "editor did not load --project:\n${log}")
endif()
if(NOT log MATCHES "editor scene loaded:")
    message(FATAL_ERROR "editor did not load the project scene:\n${log}")
endif()
if(log MATCHES "editor project failed:")
    message(FATAL_ERROR "editor reported a project load failure:\n${log}")
endif()
