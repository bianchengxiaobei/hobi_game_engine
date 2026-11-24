find_package(Threads REQUIRED)
find_package(spdlog CONFIG REQUIRED)

hbn_module_add(hbn_core
    MODULE_NAME core
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/assert.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ids.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/log.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/module_manifest.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/thread.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/time.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    PRIVATE_DEPS Threads::Threads spdlog::spdlog)

if(HBN_ECS_ROOT AND EXISTS "${HBN_ECS_ROOT}/renderer/src/core/math.h")
    target_include_directories(hbn_core PUBLIC "$<BUILD_INTERFACE:${HBN_ECS_ROOT}/renderer/src>")
    target_compile_definitions(hbn_core PUBLIC HBN_HAS_HBG_MATH=1)
endif()
