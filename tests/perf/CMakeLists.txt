if(TARGET hbn_core)
    add_executable(hbn_jobs_bench jobs_bench.cpp)
    target_link_libraries(hbn_jobs_bench PRIVATE hbn_core)
    hbn_set_engine_warnings(hbn_jobs_bench)
    hbn_set_runtime_library(hbn_jobs_bench)
    set_target_properties(hbn_jobs_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.jobs.bench_parallel
        COMMAND hbn_jobs_bench --items=1000000 --repeats=5
            --budget-ms=$<IF:$<CONFIG:Debug>,1000.0,500.0>)
    set_tests_properties(hbn.jobs.bench_parallel PROPERTIES
        LABELS "core;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_secondary)
    add_executable(hbn_secondary_bench secondary_bench.cpp)
    target_link_libraries(hbn_secondary_bench PRIVATE hbn_secondary)
    hbn_set_engine_warnings(hbn_secondary_bench)
    hbn_set_runtime_library(hbn_secondary_bench)
    set_target_properties(hbn_secondary_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.secondary.bench_springbone
        COMMAND hbn_secondary_bench --chains=400 --links=8 --frames=60 --warmup=10
            --budget-ms=$<IF:$<CONFIG:Debug>,8.0,2.0>)
    set_tests_properties(hbn.secondary.bench_springbone PROPERTIES
        LABELS "secondary;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_destruction)
    add_executable(hbn_destruction_bench destruction_bench.cpp)
    target_link_libraries(hbn_destruction_bench PRIVATE hbn_destruction)
    hbn_set_engine_warnings(hbn_destruction_bench)
    hbn_set_runtime_library(hbn_destruction_bench)
    set_target_properties(hbn_destruction_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.destruction.bench_fracture
        COMMAND hbn_destruction_bench --chunks=32 --samples=7
            --budget-ms=$<IF:$<CONFIG:Debug>,8.0,2.0>)
    set_tests_properties(hbn.destruction.bench_fracture PROPERTIES
        LABELS "secondary;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_scene)
    add_executable(hbn_vfx_particles_bench vfx_particles_bench.cpp)
    target_link_libraries(hbn_vfx_particles_bench PRIVATE hbn_scene)
    hbn_set_engine_warnings(hbn_vfx_particles_bench)
    hbn_set_runtime_library(hbn_vfx_particles_bench)
    set_target_properties(hbn_vfx_particles_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.vfx.bench_particles
        COMMAND hbn_vfx_particles_bench --particles=50000 --repeats=7
            --budget-ms=$<IF:$<CONFIG:Debug>,200.0,50.0>)
    set_tests_properties(hbn.vfx.bench_particles PROPERTIES
        LABELS "vfx;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_scene)
    add_executable(hbn_sprite_skin_bench sprite_skin_bench.cpp)
    target_link_libraries(hbn_sprite_skin_bench PRIVATE hbn_scene)
    hbn_set_engine_warnings(hbn_sprite_skin_bench)
    hbn_set_runtime_library(hbn_sprite_skin_bench)
    set_target_properties(hbn_sprite_skin_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.sprite_skin.bench_1000
        COMMAND hbn_sprite_skin_bench --instances=1000 --bones=8 --warmup=5 --repeats=7
            --budget-ms=$<IF:$<CONFIG:Debug>,1000.0,50.0>)
    set_tests_properties(hbn.sprite_skin.bench_1000 PROPERTIES
        LABELS "sprite;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_scene AND TARGET hbn_animation)
    add_executable(hbn_animator_bench animator_bench.cpp)
    target_link_libraries(hbn_animator_bench PRIVATE hbn_scene hbn_animation)
    hbn_set_engine_warnings(hbn_animator_bench)
    hbn_set_runtime_library(hbn_animator_bench)
    set_target_properties(hbn_animator_bench PROPERTIES FOLDER "tests")

    if(TARGET anim)
        target_compile_definitions(hbn_animator_bench PRIVATE HBN_HAS_ANIM=1)
        target_link_libraries(hbn_animator_bench PRIVATE anim)
    endif()

    add_test(NAME hbn.animator.bench_1000
        COMMAND hbn_animator_bench --instances=1000 --bones=8 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60>
            --budget-ms=$<IF:$<CONFIG:Debug>,20.0,8.0>)
    set_tests_properties(hbn.animator.bench_1000 PROPERTIES
        LABELS "anim;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)

    add_test(NAME hbn.animator.bench_ik_100
        COMMAND hbn_animator_bench --instances=100 --bones=11 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60> --ik
            --budget-ms=$<IF:$<CONFIG:Debug>,20.0,4.0>)
    set_tests_properties(hbn.animator.bench_ik_100 PROPERTIES
        LABELS "anim;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)

    add_test(NAME hbn.animator.bench_blend_1000
        COMMAND hbn_animator_bench --instances=1000 --bones=8 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60> --blend
            --budget-ms=$<IF:$<CONFIG:Debug>,20.0,8.0>)
    set_tests_properties(hbn.animator.bench_blend_1000 PROPERTIES
        LABELS "anim;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)

    add_test(NAME hbn.animator.bench_layers
        COMMAND hbn_animator_bench --instances=1000 --bones=8 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60> --graph-layers
            --budget-ms=$<IF:$<CONFIG:Debug>,20.0,10.0>)
    set_tests_properties(hbn.animator.bench_layers PROPERTIES
        LABELS "anim;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)

    add_test(NAME hbn.animator.bench_lod_realistic
        COMMAND hbn_animator_bench --instances=1000 --bones=8 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60> --lod-realistic
            --budget-ms=$<IF:$<CONFIG:Debug>,20.0,8.0>)
    set_tests_properties(hbn.animator.bench_lod_realistic PROPERTIES
        LABELS "anim;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

if(TARGET hbn_streaming AND TARGET hbn_scene)
    add_executable(hbn_streaming_bench streaming_bench.cpp)
    target_link_libraries(hbn_streaming_bench PRIVATE hbn_streaming hbn_scene)
    hbn_set_engine_warnings(hbn_streaming_bench)
    hbn_set_runtime_library(hbn_streaming_bench)
    set_target_properties(hbn_streaming_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.streaming.bench_stream
        COMMAND hbn_streaming_bench --frames=$<IF:$<CONFIG:Debug>,120,240>
            --budget-ms=$<IF:$<CONFIG:Debug>,200.0,16.0>)
    set_tests_properties(hbn.streaming.bench_stream PROPERTIES
        LABELS "streaming;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()

set(hbn_render_bench_available FALSE)
if(WIN32 AND TARGET hbg_app AND TARGET ecs_core AND TARGET ecs_gpu AND TARGET hbn_render)
    set(hbn_render_bench_available TRUE)
endif()

if(hbn_render_bench_available)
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

set(hbn_static_bench_has_ui FALSE)
if(TARGET hbn_ui AND HBN_ENABLE_UI AND TARGET RmlUi::RmlUi)
    set(hbn_static_bench_has_ui TRUE)
    target_link_libraries(hbn_render_static_bench PRIVATE hbn_ui)
    target_compile_definitions(hbn_render_static_bench PRIVATE
        HBN_STATIC_BENCH_HAS_UI=1
        HBN_STATIC_BENCH_UI_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../integration")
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

if(hbn_static_bench_has_ui)
    add_test(NAME hbn.render.bench_composite_d3d11
        COMMAND hbn_render_static_bench --backend=d3d11
            --count=$<IF:$<CONFIG:Debug>,200000,1000000>
            --visible=100000 --batch=1000 --width=1920 --height=1080
            --ui-documents=10 --warmup=10
            --frames=$<IF:$<CONFIG:Debug>,20,60>
            --budget-ms=$<IF:$<CONFIG:Debug>,40,16.6>)
    set_tests_properties(hbn.render.bench_composite_d3d11 PROPERTIES
        LABELS "render;perf;ui"
        RESOURCE_LOCK hbn_gpu
        SKIP_RETURN_CODE 77
        TIMEOUT 240)
endif()

endif()

if(TARGET hbn_ai AND TARGET hbn_nav)
    add_executable(hbn_ai_nav_bench ai_nav_bench.cpp)
    target_link_libraries(hbn_ai_nav_bench PRIVATE hbn_ai hbn_nav hbn_scene hbn_world hbn_core)
    if(WIN32)
        target_link_libraries(hbn_ai_nav_bench PRIVATE psapi)
    endif()
    hbn_set_engine_warnings(hbn_ai_nav_bench)
    hbn_set_runtime_library(hbn_ai_nav_bench)
    set_target_properties(hbn_ai_nav_bench PROPERTIES FOLDER "tests")

    add_test(NAME hbn.ai.bench_bt_nav_200
        COMMAND hbn_ai_nav_bench --mode=bt_nav --agents=200 --frames=60 --warmup=10
            --budget-ms=$<IF:$<CONFIG:Debug>,100.0,8.0>)
    set_tests_properties(hbn.ai.bench_bt_nav_200 PROPERTIES
        LABELS "ai;nav;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)

    add_test(NAME hbn.nav.bench_agents_1000
        COMMAND hbn_ai_nav_bench --mode=nav --agents=1000 --frames=60 --warmup=10
            --budget-ms=$<IF:$<CONFIG:Debug>,100.0,6.0>)
    set_tests_properties(hbn.nav.bench_agents_1000 PROPERTIES
        LABELS "nav;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
    add_test(NAME hbn.ai.soak_bt_nav_200
        COMMAND hbn_ai_nav_bench --mode=bt_nav --agents=200 --frames=600 --warmup=10
            --budget-ms=$<IF:$<CONFIG:Debug>,100.0,8.0>)
    set_tests_properties(hbn.ai.soak_bt_nav_200 PROPERTIES
        LABELS "ai;nav;perf;soak"
        SKIP_RETURN_CODE 77
        TIMEOUT 180)

    add_test(NAME hbn.nav.bench_build_1km
        COMMAND hbn_ai_nav_bench --mode=build --half-size=500 --cell-size=1.0
            --budget-ms=$<IF:$<CONFIG:Debug>,30000.0,30000.0>)
    set_tests_properties(hbn.nav.bench_build_1km PROPERTIES
        LABELS "nav;perf;slow"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
    add_test(NAME hbn.nav.bench_path_1000
        COMMAND hbn_ai_nav_bench --mode=path --queries=1000
            --budget-ms=$<IF:$<CONFIG:Debug>,5.0,1.0>)
    set_tests_properties(hbn.nav.bench_path_1000 PROPERTIES
        LABELS "nav;perf"
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
endif()