hbn_module_add(hbn_animation
    MODULE_NAME animation
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/animation.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/humanoid.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/ik.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)
