cmake_minimum_required(VERSION 3.25)

project(hobi_new VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HBN_ENABLE_EDITOR "Build the editor" ON)
option(HBN_ENABLE_AUDIO "Build audio" ON)
option(HBN_ENABLE_UI "Build UI" ON)
option(HBN_ENABLE_SCRIPT_CSHARP "Build C# scripting" ON)
option(HBN_ENABLE_VFX "Build VFX" OFF)
option(HBN_ENABLE_VIDEO "Build video" OFF)
option(HBN_USE_LOCAL_DEPS "Use local module checkouts" ON)
option(HBN_BUILD_TESTS "Build tests" ON)

set(HBN_ECS_ROOT "" CACHE PATH "Path to ecs-graphics")
set(HBN_PARCEL_ROOT "" CACHE PATH "Path to Parcel")
set(HBN_INPUT_ROOT "" CACHE PATH "Path to input_system")
set(HBN_ANIM_ROOT "" CACHE PATH "Path to AnimancerCpp")
set(HBN_CAMERA_ROOT "" CACHE PATH "Path to CineRig")
set(HBN_TIMELINE_ROOT "" CACHE PATH "Path to TimelineCpp")

message(STATUS "hobi_new ${PROJECT_VERSION}")
message(STATUS "  vcpkg triplet: ${VCPKG_TARGET_TRIPLET}")
message(STATUS "  editor=${HBN_ENABLE_EDITOR} audio=${HBN_ENABLE_AUDIO} ui=${HBN_ENABLE_UI}")
