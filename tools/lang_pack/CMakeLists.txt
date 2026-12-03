if(TARGET parcel_import)
    get_target_property(_hbn_parcel_import_dir parcel_import SOURCE_DIR)
    get_filename_component(_hbn_parcel_root "${_hbn_parcel_import_dir}" DIRECTORY)
    target_include_directories(parcel_import PRIVATE
        "${_hbn_parcel_root}/third_party/cgltf")
endif()

add_library(hbn_lang_pack_core STATIC EXCLUDE_FROM_ALL lang_pack.cpp)
target_include_directories(hbn_lang_pack_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hbn_lang_pack_core
    PUBLIC parcel_import parcel_pack parcel_assets parcel_serialize)
hbn_set_engine_warnings(hbn_lang_pack_core)
hbn_set_runtime_library(hbn_lang_pack_core)
set_target_properties(hbn_lang_pack_core PROPERTIES FOLDER "tools")

if(HBN_BUILD_LANG_PACK)
    add_executable(hbn_lang_pack main.cpp)
    target_link_libraries(hbn_lang_pack PRIVATE hbn_lang_pack_core)
    hbn_set_engine_warnings(hbn_lang_pack)
    hbn_set_runtime_library(hbn_lang_pack)
    set_target_properties(hbn_lang_pack PROPERTIES FOLDER "tools")
endif()