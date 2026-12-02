hbn_module_add(hbn_ui
    MODULE_NAME ui
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/ui.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_subtitle_overlay.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_input hbn_render
    PRIVATE_DEPS hbn_profile)
