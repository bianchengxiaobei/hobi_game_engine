find_package(Threads REQUIRED)
find_package(spdlog CONFIG REQUIRED)

if(HBN_PLATFORM_WINDOWS)
    set(HBN_CORE_THREAD_BACKEND
        "${PROJECT_SOURCE_DIR}/src/platform/backends/win32/thread_win32.cpp")
elseif(HBN_PLATFORM_MACOS)
    set(HBN_CORE_THREAD_BACKEND
        "${PROJECT_SOURCE_DIR}/src/platform/backends/cocoa/thread_cocoa.cpp")
elseif(HBN_PLATFORM_LINUX)
    set(HBN_CORE_THREAD_BACKEND
        "${PROJECT_SOURCE_DIR}/src/platform/backends/x11/thread_x11.cpp")
else()
    message(FATAL_ERROR "hbn_core: no thread backend for this platform")
endif()

hbn_module_add(hbn_core
    MODULE_NAME core
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/assert.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/frame_profiler.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ids.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/jobs.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/log.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/module_manifest.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/profile.cpp"
        "${HBN_CORE_THREAD_BACKEND}"
        "${CMAKE_CURRENT_SOURCE_DIR}/time.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    PRIVATE_DEPS Threads::Threads spdlog::spdlog)

if(HBN_ENABLE_JOBS)
    target_compile_definitions(hbn_core PRIVATE HBN_JOBS_ENABLED=1)
else()
    target_compile_definitions(hbn_core PRIVATE HBN_JOBS_ENABLED=0)
endif()


if(HBN_ECS_ROOT AND EXISTS "${HBN_ECS_ROOT}/renderer/src/core/math.h")
    target_include_directories(hbn_core PUBLIC "$<BUILD_INTERFACE:${HBN_ECS_ROOT}/renderer/src>")
    target_compile_definitions(hbn_core PUBLIC HBN_HAS_HBG_MATH=1)
elseif(HBN_HDRP_ROOT AND EXISTS "${HBN_HDRP_ROOT}/src/core/math.h")
    target_include_directories(hbn_core PUBLIC "$<BUILD_INTERFACE:${HBN_HDRP_ROOT}/src>")
    target_compile_definitions(hbn_core PUBLIC HBN_HAS_HBG_MATH=1)
endif()
