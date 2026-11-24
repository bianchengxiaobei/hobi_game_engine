if(NOT TARGET hbg_app OR NOT TARGET ecs_core OR NOT TARGET ecs_gpu)
    return()
endif()

add_executable(hbn_render_smoke render_smoke.cpp)
target_link_libraries(hbn_render_smoke PRIVATE hbg_app ecs_core ecs_gpu)
hbn_set_engine_warnings(hbn_render_smoke)
hbn_set_runtime_library(hbn_render_smoke)
set_target_properties(hbn_render_smoke PROPERTIES FOLDER "tests")

if(EXISTS "${HBN_ECS_ROOT}/renderer/src/app/window.h")
    file(READ "${HBN_ECS_ROOT}/renderer/src/app/window.h" hbn_ecs_window_header)
    if(hbn_ecs_window_header MATCHES "glfwWindow")
        target_compile_definitions(hbn_render_smoke PRIVATE HBN_ECS_HAS_WINDOW_GLFW_HANDLE=1)
    endif()
endif()

if(WIN32)
    add_test(NAME hbn.render.smoke_d3d11
        COMMAND hbn_render_smoke --backend=d3d11 --frames=1)
    set_tests_properties(hbn.render.smoke_d3d11 PROPERTIES
        LABELS "render;smoke"
        SKIP_RETURN_CODE 77)

    add_test(NAME hbn.render.smoke_vulkan
        COMMAND hbn_render_smoke --backend=vulkan --frames=1)
    set_tests_properties(hbn.render.smoke_vulkan PROPERTIES
        LABELS "render;smoke"
        SKIP_RETURN_CODE 77)
endif()
