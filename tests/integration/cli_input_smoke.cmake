if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED WORK_DIR OR NOT DEFINED FIXTURES)
    message(FATAL_ERROR "WORK_DIR and FIXTURES are required")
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

run_cli(schema_output schema --json)
if(NOT schema_output MATCHES "\"input.actions\"")
    message(FATAL_ERROR "schema output is missing input.actions: ${schema_output}")
endif()
if(NOT schema_output MATCHES "\"input-trace\"")
    message(FATAL_ERROR "schema output is missing run --input-trace: ${schema_output}")
endif()

run_cli(actions_output input actions --asset "${FIXTURES}/player.insys.json" --json)
if(NOT actions_output MATCHES "\"name\":\"hbn-input-test\"")
    message(FATAL_ERROR "input actions did not load fixture: ${actions_output}")
endif()
if(NOT actions_output MATCHES "\"name\":\"Jump\"")
    message(FATAL_ERROR "input actions is missing Jump: ${actions_output}")
endif()

run_cli(bindings_output input bindings --asset "${FIXTURES}/player.insys.json" --action Jump --json)
if(NOT bindings_output MATCHES "<Keyboard>/space")
    message(FATAL_ERROR "input bindings is missing Jump keyboard binding: ${bindings_output}")
endif()

run_cli(validate_output input validate --asset "${FIXTURES}/player.insys.json" --json)
if(NOT validate_output MATCHES "\"actions\":8")
    message(FATAL_ERROR "input validate returned wrong action count: ${validate_output}")
endif()

run_cli_fail(4 broken_output input validate --asset "${FIXTURES}/broken.insys.json" --json)
run_cli_fail(3 missing_output input actions --asset "${WORK_DIR}/missing.insys.json" --json)

set(baked "${WORK_DIR}/player.insysb")
run_cli(bake_output input bake --asset "${FIXTURES}/player.insys.json" --output "${baked}" --verify --json)
if(NOT EXISTS "${baked}")
    message(FATAL_ERROR "input bake did not write ${baked}")
endif()
if(NOT bake_output MATCHES "\"verified\":true")
    message(FATAL_ERROR "input bake did not verify: ${bake_output}")
endif()

set(overrides "${WORK_DIR}/bindings.json")
run_cli(rebind_output input rebind --asset "${FIXTURES}/player.insys.json" --overrides "${overrides}" --action Jump --binding 20000000000000000000000000000005 --path "<Keyboard>/j" --json)
run_cli(overrides_output input overrides --asset "${FIXTURES}/player.insys.json" --overrides "${overrides}" --json)
if(NOT overrides_output MATCHES "<Keyboard>/j")
    message(FATAL_ERROR "input overrides did not read rebind: ${overrides_output}")
endif()
run_cli(reset_output input reset --asset "${FIXTURES}/player.insys.json" --overrides "${overrides}" --all --json)
if(EXISTS "${overrides}")
    message(FATAL_ERROR "input reset --all did not remove overrides")
endif()
