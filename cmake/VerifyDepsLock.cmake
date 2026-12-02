if(NOT DEFINED LOCK OR NOT DEFINED DEPS_LOCK_MODULE)
    message(FATAL_ERROR "LOCK and DEPS_LOCK_MODULE are required")
endif()

include("${DEPS_LOCK_MODULE}")
hbn_deps_read_lock("${LOCK}")

if(DEFINED MODULE)
    set(hbn_modules_to_validate "${MODULE}")
else()
    set(hbn_modules_to_validate "${HBN_DEPS_LOCK_MODULES}")
endif()

get_filename_component(hbn_lock_dir "${LOCK}" DIRECTORY)
foreach(module IN LISTS hbn_modules_to_validate)
    hbn_deps_validate_module("${HBN_DEPS_LOCK_CONTENT}" "${module}")

    hbn_deps_get_optional_field("${HBN_DEPS_LOCK_CONTENT}" "${module}" patch patch_file)
    if(patch_file)
        if(NOT IS_ABSOLUTE "${patch_file}")
            set(patch_file "${hbn_lock_dir}/${patch_file}")
        endif()
        if(NOT EXISTS "${patch_file}")
            message(FATAL_ERROR "dependency '${module}' patch does not exist: ${patch_file}")
        endif()
    endif()
endforeach()

message(STATUS "dependency lock validation passed: ${LOCK}")
