if(WIN32)
    find_package(glfw3 CONFIG REQUIRED)
endif()

hbn_module_add(hbn_platform
    MODULE_NAME platform
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/file_system.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/platform.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)

hbn_platform_add_backend_sources(hbn_platform)

if(WIN32)
    target_link_libraries(hbn_platform PRIVATE glfw dbghelp)
endif()
