find_package(behaviortree_cpp CONFIG REQUIRED)

hbn_module_add(hbn_ai
    MODULE_NAME ai
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/ai.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_scene
    PRIVATE_DEPS BT::behaviortree_cpp
    OPTIONAL)
