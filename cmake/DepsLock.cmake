include_guard(GLOBAL)

set(HBN_DEPS_LOCK_MODULES ecs_graphics parcel input anim camera timeline)

function(hbn_deps_read_lock lock_file)
    if(NOT EXISTS "${lock_file}")
        message(FATAL_ERROR "dependency lock file does not exist: ${lock_file}")
    endif()

    file(READ "${lock_file}" content)
    string(JSON schema ERROR_VARIABLE error GET "${content}" schema)
    if(error OR NOT schema STREQUAL "1")
        message(FATAL_ERROR "unsupported dependency lock schema in ${lock_file}")
    endif()

    set(HBN_DEPS_LOCK_CONTENT "${content}" PARENT_SCOPE)
endfunction()

function(hbn_deps_get_field content module field out_var)
    string(JSON value ERROR_VARIABLE error GET "${content}" modules "${module}" "${field}")
    if(error)
        message(FATAL_ERROR "dependency '${module}' is missing field '${field}'")
    endif()
    set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(hbn_deps_get_optional_field content module field out_var)
    string(JSON value ERROR_VARIABLE error GET "${content}" modules "${module}" "${field}")
    if(error)
        set(${out_var} "" PARENT_SCOPE)
    else()
        set(${out_var} "${value}" PARENT_SCOPE)
    endif()
endfunction()

function(hbn_deps_apply_patch source_dir patch_file)
    if(NOT EXISTS "${patch_file}")
        message(FATAL_ERROR "dependency patch does not exist: ${patch_file}")
    endif()

    find_package(Git QUIET)
    if(GIT_FOUND)
        set(git "${GIT_EXECUTABLE}")
    else()
        set(git "git")
    endif()

    execute_process(
        COMMAND "${git}" -C "${source_dir}" apply --reverse --check "${patch_file}"
        RESULT_VARIABLE already_applied
        OUTPUT_QUIET ERROR_QUIET)
    if(already_applied EQUAL 0)
        message(STATUS "dependency patch already applied: ${patch_file}")
        return()
    endif()

    execute_process(
        COMMAND "${git}" -C "${source_dir}" apply --check "${patch_file}"
        RESULT_VARIABLE check_result
        OUTPUT_VARIABLE check_output ERROR_VARIABLE check_error)
    if(NOT check_result EQUAL 0)
        message(FATAL_ERROR "dependency patch cannot be applied: ${patch_file}\n${check_error}${check_output}")
    endif()

    execute_process(
        COMMAND "${git}" -C "${source_dir}" apply "${patch_file}"
        RESULT_VARIABLE apply_result
        OUTPUT_VARIABLE apply_output ERROR_VARIABLE apply_error)
    if(NOT apply_result EQUAL 0)
        message(FATAL_ERROR "failed to apply dependency patch: ${patch_file}\n${apply_error}${apply_output}")
    endif()
    message(STATUS "dependency patch applied: ${patch_file}")
endfunction()

function(hbn_deps_validate_module content module)
    hbn_deps_get_field("${content}" "${module}" url url)
    if(url STREQUAL "")
        message(FATAL_ERROR "dependency '${module}' has an empty url")
    endif()

    hbn_deps_get_field("${content}" "${module}" commit commit)
    if(commit STREQUAL "")
        message(FATAL_ERROR "dependency '${module}' has an empty commit")
    endif()
endfunction()

function(hbn_deps_root_var module out_var)
    if(module STREQUAL "ecs_graphics")
        set(${out_var} HBN_ECS_ROOT PARENT_SCOPE)
    elseif(module STREQUAL "parcel")
        set(${out_var} HBN_PARCEL_ROOT PARENT_SCOPE)
    elseif(module STREQUAL "input")
        set(${out_var} HBN_INPUT_ROOT PARENT_SCOPE)
    elseif(module STREQUAL "anim")
        set(${out_var} HBN_ANIM_ROOT PARENT_SCOPE)
    elseif(module STREQUAL "camera")
        set(${out_var} HBN_CAMERA_ROOT PARENT_SCOPE)
    elseif(module STREQUAL "timeline")
        set(${out_var} HBN_TIMELINE_ROOT PARENT_SCOPE)
    else()
        message(FATAL_ERROR "unknown dependency '${module}'")
    endif()
endfunction()
