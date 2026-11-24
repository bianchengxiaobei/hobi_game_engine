if(NOT DEFINED SMOKE OR NOT DEFINED CRASH_DIR)
    message(FATAL_ERROR "SMOKE and CRASH_DIR are required")
endif()

file(REMOVE_RECURSE "${CRASH_DIR}")
file(MAKE_DIRECTORY "${CRASH_DIR}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "HBN_DIAGNOSTICS_CRASH_DIR=${CRASH_DIR}" "${SMOKE}"
    RESULT_VARIABLE result
    OUTPUT_QUIET
    ERROR_QUIET)

if(result EQUAL 0)
    message(FATAL_ERROR "crash smoke exited successfully")
endif()

file(GLOB dumps "${CRASH_DIR}/crashes/*.dmp")
list(LENGTH dumps dump_count)
if(dump_count EQUAL 0)
    message(FATAL_ERROR "crash smoke did not produce a minidump")
endif()

file(REMOVE_RECURSE "${CRASH_DIR}")
