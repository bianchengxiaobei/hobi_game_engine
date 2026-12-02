if(NOT WIN32 OR NOT TARGET hbg_app OR NOT TARGET hbn_render OR NOT TARGET ecs_core)
    message(STATUS "examples: skipped (Windows + ecs-graphics renderer required)")
    return()
endif()

add_subdirectory(hello-cube)
