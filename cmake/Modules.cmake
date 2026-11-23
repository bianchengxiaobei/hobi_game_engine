function(hbn_set_engine_warnings target)
    if(NOT TARGET ${target})
        return()
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4
            /utf-8
            /WX
            "$<$<COMPILE_LANGUAGE:CXX>:/permissive->"
            "$<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>")
    else()
        target_compile_options(${target} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Werror)
    endif()
endfunction()

function(hbn_module_add target)
    set(options OPTIONAL)
    set(one_value_args MODULE_NAME)
    set(multi_value_args SOURCES PUBLIC_INCLUDE DEPS PRIVATE_DEPS)
    cmake_parse_arguments(ARG "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    if(NOT target)
        message(FATAL_ERROR "hbn_module_add: missing target name")
    endif()
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "hbn_module_add(${target}): unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(TARGET ${target})
        message(FATAL_ERROR "hbn_module_add: target '${target}' already exists")
    endif()
    if(NOT ARG_SOURCES AND ARG_PRIVATE_DEPS)
        message(FATAL_ERROR "hbn_module_add(${target}): header-only modules cannot have PRIVATE_DEPS")
    endif()

    if(ARG_SOURCES)
        add_library(${target} STATIC ${ARG_SOURCES})
        hbn_set_engine_warnings(${target})
        hbn_set_runtime_library(${target})
        hbn_apply_platform(${target})
    else()
        add_library(${target} INTERFACE)
    endif()

    if(ARG_PUBLIC_INCLUDE)
        set(includes "")
        foreach(include IN LISTS ARG_PUBLIC_INCLUDE)
            if(IS_ABSOLUTE "${include}")
                list(APPEND includes "$<BUILD_INTERFACE:${include}>")
            else()
                list(APPEND includes "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/${include}>")
            endif()
        endforeach()
        target_include_directories(${target} PUBLIC ${includes})
    endif()

    if(ARG_DEPS)
        target_link_libraries(${target} PUBLIC ${ARG_DEPS})
    endif()
    if(ARG_PRIVATE_DEPS)
        target_link_libraries(${target} PRIVATE ${ARG_PRIVATE_DEPS})
    endif()

    if(ARG_MODULE_NAME)
        set(module_name "${ARG_MODULE_NAME}")
    else()
        string(REGEX REPLACE "^hbn_" "" module_name "${target}")
    endif()

    set_target_properties(${target} PROPERTIES
        HBN_MODULE ON
        HBN_MODULE_NAME "${module_name}"
        HBN_MODULE_DEPENDS "${ARG_DEPS}"
        HBN_MODULE_OPTIONAL "${ARG_OPTIONAL}")
    set_property(GLOBAL APPEND PROPERTY HBN_MODULE_TARGETS ${target})
endfunction()

function(hbn_write_if_different path content)
    set(tmp "${path}.tmp")
    file(WRITE "${tmp}" "${content}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${tmp}" "${path}"
        RESULT_VARIABLE result)
    file(REMOVE "${tmp}")
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Failed to write ${path}")
    endif()
endfunction()

function(hbn_modules_begin)
    set_property(GLOBAL PROPERTY HBN_MODULE_TARGETS "")
    set_property(GLOBAL PROPERTY HBN_MODULES_FINALIZED FALSE)
    set(HBN_MODULES_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/hbn_modules"
        CACHE PATH "Generated module registry directory")
endfunction()

function(hbn_modules_finalize)
    get_property(finalized GLOBAL PROPERTY HBN_MODULES_FINALIZED)
    if(finalized)
        message(FATAL_ERROR "hbn_modules_finalize called twice")
    endif()

    get_property(targets GLOBAL PROPERTY HBN_MODULE_TARGETS)
    list(LENGTH targets module_count)

    set(names "")
    foreach(target IN LISTS targets)
        get_target_property(name ${target} HBN_MODULE_NAME)
        if(name IN_LIST names)
            message(FATAL_ERROR "Duplicate module name '${name}'")
        endif()
        list(APPEND names "${name}")
    endforeach()

    set(json "{\n  \"schema\": 1,\n  \"modules\": [")
    set(cpp "#include <hbn/core/module_manifest.hpp>\n\nnamespace hbn::detail {\n")
    set(entries "")
    set(index 0)
    set(first TRUE)

    foreach(target IN LISTS targets)
        get_target_property(name ${target} HBN_MODULE_NAME)
        get_target_property(depends ${target} HBN_MODULE_DEPENDS)
        get_target_property(optional ${target} HBN_MODULE_OPTIONAL)
        if(NOT depends)
            set(depends "")
        endif()
        if(optional)
            set(optional_literal "true")
        else()
            set(optional_literal "false")
        endif()

        if(first)
            set(first FALSE)
        else()
            string(APPEND json ",")
        endif()
        string(APPEND json "\n    {\"name\": \"${name}\", \"target\": \"${target}\", \"optional\": ${optional_literal}, \"requires\": [")

        set(require_names "")
        foreach(depend IN LISTS depends)
            list(FIND targets "${depend}" depend_index)
            if(depend_index EQUAL -1)
                message(FATAL_ERROR "Module '${name}' depends on unknown module target '${depend}'")
            endif()
            list(GET names ${depend_index} depend_name)
            list(APPEND require_names "${depend_name}")
        endforeach()

        set(first_require TRUE)
        foreach(require IN LISTS require_names)
            if(first_require)
                set(first_require FALSE)
            else()
                string(APPEND json ", ")
            endif()
            string(APPEND json "\"${require}\"")
        endforeach()
        string(APPEND json "]}")

        string(APPEND cpp "static const char* const kDependencies_${index}[] = {")
        set(first_require TRUE)
        foreach(require IN LISTS require_names)
            if(first_require)
                set(first_require FALSE)
            else()
                string(APPEND cpp ", ")
            endif()
            string(APPEND cpp "\"${require}\"")
        endforeach()
        if(NOT first_require)
            string(APPEND cpp ", ")
        endif()
        string(APPEND cpp "nullptr};\n")

        string(APPEND entries "    {\"${name}\", \"${target}\", kModuleApiVersion, ${optional_literal}, kDependencies_${index}},\n")
        math(EXPR index "${index}+1")
    endforeach()

    if(module_count EQUAL 0)
        string(APPEND entries "    {nullptr, nullptr, 0u, false, nullptr},\n")
    endif()

    string(APPEND json "\n  ]\n}\n")
    string(APPEND cpp "\nconst GeneratedModuleDesc kGeneratedModules[] = {\n")
    string(APPEND cpp "${entries}")
    string(APPEND cpp "};\n\nconst std::size_t kGeneratedModuleCount = ${module_count}u;\n\n}\n")

    file(MAKE_DIRECTORY "${HBN_MODULES_GENERATED_DIR}")
    set(manifest "${HBN_MODULES_GENERATED_DIR}/modules.json")
    set(generated_cpp "${HBN_MODULES_GENERATED_DIR}/modules.gen.cpp")
    hbn_write_if_different("${manifest}" "${json}")
    hbn_write_if_different("${generated_cpp}" "${cpp}")

    add_library(hbn_modules_gen STATIC "${generated_cpp}")
    target_include_directories(hbn_modules_gen PRIVATE "${PROJECT_SOURCE_DIR}/include")
    hbn_set_engine_warnings(hbn_modules_gen)
    hbn_set_runtime_library(hbn_modules_gen)
    hbn_apply_platform(hbn_modules_gen)
    set_target_properties(hbn_modules_gen PROPERTIES FOLDER "generated")

    if(HBN_BUILD_TESTS)
        add_test(NAME hbn.contract.modules
            COMMAND "${CMAKE_COMMAND}"
                "-DMANIFEST=${manifest}"
                "-DGENERATED_CPP=${generated_cpp}"
                "-DEXPECTED_COUNT=${module_count}"
                -P "${PROJECT_SOURCE_DIR}/cmake/VerifyModules.cmake")
        set_tests_properties(hbn.contract.modules PROPERTIES LABELS contract)
    endif()

    set_property(GLOBAL PROPERTY HBN_MODULES_FINALIZED TRUE)
endfunction()

function(hbn_add_min_target)
    if(TARGET hbn_min)
        return()
    endif()
    if(NOT TARGET hbn_modules_gen)
        message(FATAL_ERROR "hbn_add_min_target: call hbn_modules_finalize first")
    endif()
    add_library(hbn_min INTERFACE)
    target_link_libraries(hbn_min INTERFACE hbn_modules_gen)
    if(TARGET hbn_core)
        target_link_libraries(hbn_min INTERFACE hbn_core)
    endif()
    if(TARGET hbn_platform)
        target_link_libraries(hbn_min INTERFACE hbn_platform)
    endif()
    target_include_directories(hbn_min INTERFACE "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>")
    add_library(hbn::min ALIAS hbn_min)
endfunction()
