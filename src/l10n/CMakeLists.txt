hbn_module_add(hbn_l10n
    MODULE_NAME l10n
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/json.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/localization.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core)