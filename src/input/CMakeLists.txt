hbn_module_add(hbn_input
    MODULE_NAME input
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/input.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform)
