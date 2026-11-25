if(NOT HBN_ECS_ROOT)
    message(STATUS "ecs-graphics integration: disabled (HBN_ECS_ROOT is empty)")
    return()
endif()

if(NOT EXISTS "${HBN_ECS_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "HBN_ECS_ROOT does not contain ecs-graphics: ${HBN_ECS_ROOT}")
endif()

if(NOT TARGET EnTT::EnTT)
    message(FATAL_ERROR "ecs-graphics integration requires the host EnTT target")
endif()

set(ECS_GRAPHICS_BUILD_TESTS OFF CACHE BOOL "Disable ecs-graphics tests in hobi_new" FORCE)
set(HBG_BUILD_TESTS OFF CACHE BOOL "Disable renderer tests in hobi_new" FORCE)
set(HBG_BUILD_SHADER_TOOLS OFF CACHE BOOL "Disable renderer shader tools in hobi_new" FORCE)
set(HBG_BUILD_SHADERS OFF CACHE BOOL "Use checked-in renderer shaders" FORCE)
set(HBG_IDL_CODEGEN OFF CACHE BOOL "Use checked-in renderer IDL output" FORCE)

if(NOT ECS_GRAPHICS_ENTT_DIR)
    set(HBN_ENTT_SHIM_DIR "${CMAKE_BINARY_DIR}/hbn_entt_shim")
    file(MAKE_DIRECTORY "${HBN_ENTT_SHIM_DIR}")
    file(WRITE "${HBN_ENTT_SHIM_DIR}/CMakeLists.txt" "# Host EnTT target is already available.\n")
    set(ECS_GRAPHICS_ENTT_DIR "${HBN_ENTT_SHIM_DIR}" CACHE PATH
        "Shim used to reuse the host EnTT target" FORCE)
endif()

add_subdirectory("${HBN_ECS_ROOT}" "${CMAKE_BINARY_DIR}/modules/ecs_graphics" EXCLUDE_FROM_ALL)

foreach(required hbg_app ecs_core ecs_gpu ecs_deform)
    if(NOT TARGET ${required})
        message(FATAL_ERROR "ecs-graphics did not define required target '${required}'")
    endif()
endforeach()

if(TARGET hbn_full)
    target_link_libraries(hbn_full INTERFACE hbg_app ecs_core ecs_gpu)
endif()

message(STATUS "ecs-graphics integration: ${HBN_ECS_ROOT}")
