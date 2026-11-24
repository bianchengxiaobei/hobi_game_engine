if(NOT DEFINED LOCK OR NOT DEFINED DEPS_LOCK_MODULE)
    message(FATAL_ERROR "LOCK and DEPS_LOCK_MODULE are required")
endif()

include("${DEPS_LOCK_MODULE}")
hbn_deps_read_lock("${LOCK}")

if(DEFINED MODULE)
    hbn_deps_validate_module("${HBN_DEPS_LOCK_CONTENT}" "${MODULE}")
else()
    foreach(module IN LISTS HBN_DEPS_LOCK_MODULES)
        hbn_deps_validate_module("${HBN_DEPS_LOCK_CONTENT}" "${module}")
    endforeach()
endif()

message(STATUS "dependency lock validation passed: ${LOCK}")
