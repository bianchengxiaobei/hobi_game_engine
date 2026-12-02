add_library(hbn_anim_retarget_core STATIC AnimRetarget.cpp)
target_include_directories(hbn_anim_retarget_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hbn_anim_retarget_core
    PUBLIC anim::anim
    PRIVATE anim_converter_core)
hbn_set_engine_warnings(hbn_anim_retarget_core)
hbn_set_runtime_library(hbn_anim_retarget_core)
set_target_properties(hbn_anim_retarget_core PROPERTIES FOLDER "tools")

add_executable(hbn_anim_retarget main.cpp)
target_link_libraries(hbn_anim_retarget PRIVATE hbn_anim_retarget_core)
hbn_set_engine_warnings(hbn_anim_retarget)
hbn_set_runtime_library(hbn_anim_retarget)
set_target_properties(hbn_anim_retarget PROPERTIES FOLDER "tools")
