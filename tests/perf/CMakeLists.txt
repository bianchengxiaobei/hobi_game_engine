if(NOT WIN32 OR NOT TARGET hbg_app OR NOT TARGET ecs_core OR NOT TARGET ecs_gpu OR
   NOT TARGET hbn_render)
    return()
endif()

add_executable(hbn_render_static_bench static_bench.cpp)
target_link_libraries(hbn_render_static_bench PRIVATE hbn_render hbg_app ecs_core ecs_gpu)
hbn_set_engine_warnings(hbn_render_static_bench)
hbn_set_runtime_library(hbn_render_static_bench)
set_target_properties(hbn_render_static_bench PROPERTIES FOLDER "tests")

if(EXISTS "${HBN_ECS_ROOT}/renderer/src/app/window.h")
    file(READ "${HBN_ECS_ROOT}/renderer/src/app/window.h" hbn_ecs_window_header)
    if(hbn_ecs_window_header MATCHES "glfwWindow")
        target_compile_definitions(hbn_render_static_bench PRIVATE HBN_ECS_HAS_WINDOW_GLFW_HANDLE=1)
    endif()
endif()

foreach(backend d3d11 vulkan)
    add_test(NAME hbn.render.bench_static_${backend}
        COMMAND hbn_render_static_bench --backend=${backend}
            --count=$<IF:$<CONFIG:Debug>,200000,1000000>
            --visible=100000 --batch=1000 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60>
            --budget-ms=$<IF:$<CONFIG:Debug>,40,16.6>)
    set_tests_properties(hbn.render.bench_static_${backend} PROPERTIES
        LABELS "render;perf"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 240)
endforeach()
