include(DepsLock)

if(NOT VCPKG_TARGET_TRIPLET)
    message(FATAL_ERROR "hobi_new requires vcpkg manifest mode; configure with a CMake preset")
endif()

set(HBN_THIRD_PARTY_DIR "${PROJECT_SOURCE_DIR}/third_party" CACHE PATH "Vendored third-party directory")
if(NOT EXISTS "${HBN_THIRD_PARTY_DIR}/imgui/imgui.h")
    message(FATAL_ERROR "Vendored Dear ImGui not found under ${HBN_THIRD_PARTY_DIR}/imgui")
endif()

if(NOT HBG_IMGUI_DIR)
    set(HBG_IMGUI_DIR "${HBN_THIRD_PARTY_DIR}/imgui" CACHE PATH "Dear ImGui directory shared with the renderer")
endif()

if(NOT DEFINED FETCHCONTENT_BASE_DIR)
    set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps" CACHE PATH "Shared FetchContent cache")
endif()

set(HBN_DEPS_LOCK "${PROJECT_SOURCE_DIR}/deps.lock.json" CACHE FILEPATH
    "Dependency lock file consumed by Dependencies.cmake")
set(HBN_DEPS "" CACHE STRING
    "Semicolon-separated dependency lock keys to resolve; empty means all modules")

hbn_deps_read_lock("${HBN_DEPS_LOCK}")
get_filename_component(hbn_deps_lock_dir "${HBN_DEPS_LOCK}" DIRECTORY)
if(HBN_DEPS)
    set(hbn_requested_deps ${HBN_DEPS})
else()
    set(hbn_requested_deps ${HBN_DEPS_LOCK_MODULES})
endif()

include(FetchContent)
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()

foreach(module IN LISTS hbn_requested_deps)
    if(NOT module IN_LIST HBN_DEPS_LOCK_MODULES)
        message(FATAL_ERROR "HBN_DEPS contains unknown dependency '${module}'")
    endif()

    hbn_deps_root_var("${module}" root_var)
    set(root "${${root_var}}")

    if(HBN_USE_LOCAL_DEPS AND NOT root)
        message(STATUS "dependency ${module}: skipped (set ${root_var} or use HBN_USE_LOCAL_DEPS=OFF)")
        continue()
    endif()

    hbn_deps_validate_module("${HBN_DEPS_LOCK_CONTENT}" "${module}")

    if(HBN_USE_LOCAL_DEPS)
        if(NOT EXISTS "${root}")
            message(FATAL_ERROR "${root_var} does not exist: ${root}")
        endif()
        set(source_dir "${root}")
        set(mode "local")
    else()
        hbn_deps_get_field("${HBN_DEPS_LOCK_CONTENT}" "${module}" url url)
        hbn_deps_get_field("${HBN_DEPS_LOCK_CONTENT}" "${module}" commit commit)

        FetchContent_Declare(${module}
            GIT_REPOSITORY "${url}"
            GIT_TAG "${commit}"
            GIT_SHALLOW FALSE)
        FetchContent_GetProperties(${module})
        if(NOT ${module}_POPULATED)
            FetchContent_Populate(${module})
        endif()
        set(source_dir "${${module}_SOURCE_DIR}")
        set(mode "fetch")
    endif()

    hbn_deps_get_optional_field("${HBN_DEPS_LOCK_CONTENT}" "${module}" patch patch_file)
    if(patch_file)
        if(NOT IS_ABSOLUTE "${patch_file}")
            set(patch_file "${hbn_deps_lock_dir}/${patch_file}")
        endif()
        hbn_deps_apply_patch("${source_dir}" "${patch_file}")
    endif()

    string(TOUPPER "${module}" module_upper)
    set(HBN_DEP_${module_upper}_SOURCE_DIR "${source_dir}" CACHE INTERNAL
        "Resolved source directory for ${module}")
    set(${root_var} "${source_dir}" CACHE PATH "Resolved source directory for ${module}" FORCE)
    message(STATUS "dependency ${module}: ${mode} -> ${source_dir}")
endforeach()

option(HBN_ENABLE_TRACY "Enable Tracy instrumentation" ON)

find_package(Tracy CONFIG REQUIRED)
find_package(Jolt CONFIG REQUIRED)
add_library(hbn_profile INTERFACE)
if(HBN_ENABLE_TRACY)
    target_link_libraries(hbn_profile INTERFACE Tracy::TracyClient)
    if(MSVC)
        target_link_libraries(hbn_profile INTERFACE delayimp)
        target_link_options(hbn_profile INTERFACE "/DELAYLOAD:TracyClient.dll")
    endif()
    target_compile_definitions(hbn_profile INTERFACE TRACY_ENABLE=1)
else()
    get_target_property(hbn_tracy_include_dirs Tracy::TracyClient INTERFACE_INCLUDE_DIRECTORIES)
    target_include_directories(hbn_profile INTERFACE ${hbn_tracy_include_dirs})
endif()
