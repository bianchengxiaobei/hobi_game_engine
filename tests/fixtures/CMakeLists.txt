if(NOT TARGET parcel_pack OR NOT TARGET parcel_serialize)
    return()
endif()

if(NOT TARGET anim)
    return()
endif()

add_executable(hbn_sample_pack sample_pack.cpp)
target_link_libraries(hbn_sample_pack PRIVATE parcel_serialize parcel_pack hbn_scene anim)
hbn_set_engine_warnings(hbn_sample_pack)
hbn_set_runtime_library(hbn_sample_pack)
set_target_properties(hbn_sample_pack PROPERTIES FOLDER "tests")
