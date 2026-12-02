add_library(hbn_stb_vorbis STATIC "${PROJECT_SOURCE_DIR}/third_party/stb/stb_vorbis.c")
if(MSVC)
    target_compile_options(hbn_stb_vorbis PRIVATE /W0 /WX-)
else()
    target_compile_options(hbn_stb_vorbis PRIVATE -w)
endif()
hbn_set_runtime_library(hbn_stb_vorbis)

hbn_module_add(hbn_audio
    MODULE_NAME audio
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/audio.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_asset hbn_timeline
    PRIVATE_DEPS hbn_stb_vorbis)
