find_package(spdlog CONFIG REQUIRED)

hbn_module_add(hbn_diagnostics
    MODULE_NAME diagnostics
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/diagnostics.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_platform
    PRIVATE_DEPS spdlog::spdlog hbn_profile)
