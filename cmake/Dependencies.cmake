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

set(HBN_LOCAL_DEPS_ROOT "" CACHE PATH "Parent directory containing local dependency checkouts")

foreach(root HBN_ECS_ROOT HBN_PARCEL_ROOT HBN_INPUT_ROOT HBN_ANIM_ROOT HBN_CAMERA_ROOT HBN_TIMELINE_ROOT)
    if(${root} AND NOT EXISTS "${${root}}")
        message(FATAL_ERROR "${root} does not exist: ${${root}}")
    endif()
endforeach()
