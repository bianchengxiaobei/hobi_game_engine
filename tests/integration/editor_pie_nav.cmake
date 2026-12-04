if(NOT EDITOR OR NOT NAV_BAKE OR NOT ROOT)
    message(FATAL_ERROR "editor_pie_nav requires EDITOR, NAV_BAKE, and ROOT")
endif()

file(REMOVE_RECURSE "${ROOT}")
file(MAKE_DIRECTORY "${ROOT}")

execute_process(
    COMMAND "${NAV_BAKE}" --demo "--output=${ROOT}/demo.hbnnav"
    RESULT_VARIABLE bake_result
    OUTPUT_VARIABLE bake_output
    ERROR_VARIABLE bake_error)
if(NOT bake_result EQUAL 0 OR NOT EXISTS "${ROOT}/demo.hbnnav")
    message(FATAL_ERROR "navmesh bake failed (${bake_result}): ${bake_output}${bake_error}")
endif()

execute_process(
    COMMAND "${EDITOR}"
        --frames=120
        --pie-cycles=2
        --expect-ai-trees=0
        "--navmesh=${ROOT}/demo.hbnnav"
    RESULT_VARIABLE editor_result
    OUTPUT_VARIABLE editor_output
    ERROR_VARIABLE editor_error
    TIMEOUT 60)
if(NOT editor_result EQUAL 0)
    message(FATAL_ERROR "editor PIE navmesh failed (${editor_result}): ${editor_output}${editor_error}")
endif()
if(NOT editor_error MATCHES "PIE cycles passed: 2")
    message(FATAL_ERROR "editor PIE navmesh did not complete 2 cycles: ${editor_output}${editor_error}")
endif()
if(NOT editor_error MATCHES "PIE AI ready: 0 trees, 0 failed")
    message(FATAL_ERROR "editor PIE did not initialize the AI service: ${editor_output}${editor_error}")
endif()
