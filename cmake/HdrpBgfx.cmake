# hdrp-bgfx fallback renderer integration.
#
# Backend selection follows D029: ecs-graphics wins when HBN_ECS_ROOT is set.
# Otherwise HBN_HDRP_ROOT opts into the hdrp-bgfx renderer. The hdrp adapter is
# degraded for now: ECS draw source, GPU deformation, scene picking, the RmlUi
# UI pass and VFX are not wired on this path yet.

if(HBN_ECS_ROOT)
    return()
endif()

if(NOT HBN_HDRP_ROOT AND HBN_HDRP_AUTO AND
   EXISTS "E:/Learn/hdrp-bgfx/CMakeLists.txt")
    set(HBN_HDRP_ROOT "E:/Learn/hdrp-bgfx" CACHE PATH
        "Auto-detected hdrp-bgfx fallback renderer" FORCE)
endif()

if(NOT HBN_HDRP_ROOT)
    message(STATUS "hdrp-bgfx integration: disabled (HBN_HDRP_ROOT is empty)")
    return()
endif()

if(NOT EXISTS "${HBN_HDRP_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "HBN_HDRP_ROOT does not contain hdrp-bgfx: ${HBN_HDRP_ROOT}")
endif()

set(HBN_HAS_HDRP ON CACHE BOOL "hdrp-bgfx renderer backend is enabled" FORCE)

# Reuse the local bgfx checkout that hdrp-bgfx already populated when present,
# so embedding does not fetch a second copy of bgfx.
if(NOT HBG_BGFX_CMAKE_DIR AND
   EXISTS "${HBN_HDRP_ROOT}/build/vs2022/_deps/bgfx.cmake-src")
    set(HBG_BGFX_CMAKE_DIR "${HBN_HDRP_ROOT}/build/vs2022/_deps/bgfx.cmake-src" CACHE PATH
        "bgfx.cmake used by the embedded hdrp-bgfx renderer" FORCE)
endif()
if(NOT HBG_BGFX_SOURCE_DIR AND
   EXISTS "${HBN_HDRP_ROOT}/build/vs2022/_deps/bgfx-src")
    set(HBG_BGFX_SOURCE_DIR "${HBN_HDRP_ROOT}/build/vs2022/_deps/bgfx-src" CACHE PATH
        "bgfx sources used by the embedded hdrp-bgfx renderer" FORCE)
endif()

# Reuse the dependency checkouts hdrp-bgfx already populated when available.
foreach(dep cgltf mikktspace xatlas nlohmann_json)
    string(TOUPPER "${dep}" dep_upper)
    if(NOT HBG_${dep_upper}_DIR AND
       EXISTS "${HBN_HDRP_ROOT}/build/vs2022/_deps/${dep}-src")
        set(HBG_${dep_upper}_DIR "${HBN_HDRP_ROOT}/build/vs2022/_deps/${dep}-src" CACHE PATH
            "Local ${dep} checkout used by the embedded hdrp-bgfx renderer" FORCE)
    endif()
endforeach()
if(NOT TARGET glfw AND NOT HBG_GLFW_DIR AND
   EXISTS "${HBN_HDRP_ROOT}/build/vs2022/_deps/glfw-src")
    set(HBG_GLFW_DIR "${HBN_HDRP_ROOT}/build/vs2022/_deps/glfw-src" CACHE PATH
        "Local GLFW checkout used by the embedded hdrp-bgfx renderer" FORCE)
endif()

set(HBG_BUILD_TESTS OFF CACHE BOOL "Disable hdrp-bgfx tests in hobi_new" FORCE)
set(HBG_BUILD_SHADER_TOOLS OFF CACHE BOOL "Disable hdrp-bgfx shaderc tools in hobi_new" FORCE)
set(HBG_BUILD_DAWNBAKE OFF CACHE BOOL "Disable hdrp-bgfx dawnbake tool in hobi_new" FORCE)
set(HBG_BUILD_SHADER_ANALYSIS OFF CACHE BOOL "Disable hdrp-bgfx shader analysis in hobi_new" FORCE)
set(HBG_BUILD_DAWN_GRPC OFF CACHE BOOL "Disable hdrp-bgfx Dawn gRPC in hobi_new" FORCE)
set(HBG_BUILD_VFX ON CACHE BOOL "Build the hdrp-bgfx VFX runtime (required by hbg_app)" FORCE)
set(HBG_SKIP_MAIN_SHADER_BUILD ON CACHE BOOL "Reuse checked-in hdrp-bgfx shaders" FORCE)
set(HBG_IDL_CODEGEN OFF CACHE BOOL "Reuse checked-in hdrp-bgfx IDL output" FORCE)
set(HBG_ENABLE_PARCEL OFF CACHE BOOL "Disable the hdrp-bgfx Parcel bridge (D025)" FORCE)
set(HBG_ENABLE_DRACO OFF CACHE BOOL "Disable Draco in the embedded renderer" FORCE)
set(HBG_ENABLE_BASISU OFF CACHE BOOL "Disable Basis Universal in the embedded renderer" FORCE)

add_subdirectory("${HBN_HDRP_ROOT}" "${CMAKE_BINARY_DIR}/modules/hdrp_bgfx" EXCLUDE_FROM_ALL)

foreach(required hbg_core hbg_gfx hbg_shader hbg_asset hbg_app)
    if(NOT TARGET ${required})
        message(FATAL_ERROR "hdrp-bgfx did not define required target '${required}'")
    endif()
endforeach()

# D028: the engine must not build module demos/tools. Target-level exclusion keeps
# hdrp's executable/custom targets out of the default build.
foreach(hdrp_target hbg sg_generate_surface sgbake hbg_shaders hbg_sg_spike_shaders
        hbg_vfx_attributes_dump hbg_vfx_expression_dump vfxbake)
    if(TARGET ${hdrp_target})
        set_target_properties(${hdrp_target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endforeach()

message(STATUS "hdrp-bgfx integration: ${HBN_HDRP_ROOT}")