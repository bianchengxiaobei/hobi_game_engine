find_package(recastnavigation CONFIG REQUIRED)
find_package(behaviortree_cpp CONFIG REQUIRED)

function(hbn_ai0_pick_target out_var)
    foreach(candidate IN LISTS ARGN)
        if(TARGET ${candidate})
            set(${out_var} ${candidate} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "none of the expected targets exist: ${ARGN}")
endfunction()

hbn_ai0_pick_target(HBN_AI0_RECAST RecastNavigation::Recast recastnavigation::Recast Recast)
hbn_ai0_pick_target(HBN_AI0_DETOUR RecastNavigation::Detour recastnavigation::Detour Detour)
hbn_ai0_pick_target(HBN_AI0_DETOUR_CROWD RecastNavigation::DetourCrowd recastnavigation::DetourCrowd DetourCrowd)
hbn_ai0_pick_target(HBN_AI0_BT BT::behaviortree_cpp behaviortree_cpp behaviortree_cpp::behaviortree_cpp)

add_executable(hbn_ai0_spike main.cpp)
target_compile_features(hbn_ai0_spike PRIVATE cxx_std_20)
target_link_libraries(hbn_ai0_spike PRIVATE
    ${HBN_AI0_RECAST}
    ${HBN_AI0_DETOUR}
    ${HBN_AI0_DETOUR_CROWD}
    ${HBN_AI0_BT})

if(TARGET parcel_scene)
    target_sources(hbn_ai0_spike PRIVATE parcel_probe.cpp)
    target_compile_definitions(hbn_ai0_spike PRIVATE HBN_AI0_HAS_PARCEL=1)
    target_link_libraries(hbn_ai0_spike PRIVATE parcel_scene parcel_serialize)
endif()

if(TARGET hbn_physics AND TARGET hbn_scene AND TARGET hbn_world)
    add_executable(hbn_ai0_character_spike character_spike.cpp)
    target_compile_features(hbn_ai0_character_spike PRIVATE cxx_std_20)
    target_link_libraries(hbn_ai0_character_spike PRIVATE hbn_physics hbn_scene hbn_world)
endif()
