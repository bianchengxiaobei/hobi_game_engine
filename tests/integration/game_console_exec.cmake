if(NOT DEFINED GAME)
    message(FATAL_ERROR "GAME is required")
endif()

execute_process(
    COMMAND "${GAME}" --headless --frames=1 --no-audio --console-exec=help
        "--console-exec=echo console-exec-ok"
        "--console-exec=cvar.set time.scale 0.5"
        "--console-exec=cvar.get time.scale"
    RESULT_VARIABLE success_code
    OUTPUT_VARIABLE success_output
    ERROR_VARIABLE success_error)
if(NOT success_code EQUAL 0)
    message(FATAL_ERROR "console exec failed (${success_code}): ${success_output}${success_error}")
endif()
if(NOT "${success_output}${success_error}" MATCHES "console-exec-ok")
    message(FATAL_ERROR "console exec did not print echo output: ${success_output}${success_error}")
endif()
if(NOT "${success_output}${success_error}" MATCHES "time\\.scale = 0\\.5")
    message(FATAL_ERROR "console exec did not update time.scale: ${success_output}${success_error}")
endif()

execute_process(
    COMMAND "${GAME}" --headless --frames=1 --no-audio
        --console-exec=missing-command
    RESULT_VARIABLE failure_code
    OUTPUT_VARIABLE failure_output
    ERROR_VARIABLE failure_error)
if(failure_code EQUAL 0)
    message(FATAL_ERROR "unknown console command unexpectedly succeeded")
endif()
if(NOT "${failure_output}${failure_error}" MATCHES "unknown command")
    message(FATAL_ERROR "unknown console command did not report an error: ${failure_output}${failure_error}")
endif()

execute_process(
    COMMAND "${GAME}" --headless --frames=1 --no-audio
        --console-exec=gpu.capture
    RESULT_VARIABLE capture_code
    OUTPUT_VARIABLE capture_output
    ERROR_VARIABLE capture_error)
if(capture_code EQUAL 0)
    message(FATAL_ERROR "gpu.capture unexpectedly succeeded without a render device")
endif()
if(NOT "${capture_output}${capture_error}" MATCHES "gpu\\.capture failed: .*render device")
    message(FATAL_ERROR "gpu.capture did not report an error: ${capture_output}${capture_error}")
endif()
