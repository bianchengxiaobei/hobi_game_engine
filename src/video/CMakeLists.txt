find_package(FFMPEG QUIET)

set(HBN_FFMPEG_ROOT "" CACHE PATH "Optional prebuilt FFmpeg root when vcpkg FFmpeg is unavailable")
if(NOT FFMPEG_FOUND AND HBN_FFMPEG_ROOT)
    set(_hbn_ffmpeg_includes "${HBN_FFMPEG_ROOT}/include")
    set(_hbn_ffmpeg_libs "")
    foreach(_component avcodec avformat avutil swscale swresample)
        find_library(HBN_FFMPEG_${_component}_LIBRARY
            NAMES ${_component}
            HINTS "${HBN_FFMPEG_ROOT}/lib"
            NO_DEFAULT_PATH)
        if(NOT HBN_FFMPEG_${_component}_LIBRARY)
            message(FATAL_ERROR "HBN_FFMPEG_ROOT is missing ${_component}.lib")
        endif()
        list(APPEND _hbn_ffmpeg_libs "${HBN_FFMPEG_${_component}_LIBRARY}")
    endforeach()
    set(FFMPEG_FOUND TRUE)
    set(FFMPEG_INCLUDE_DIRS "${_hbn_ffmpeg_includes}")
    set(FFMPEG_LIBRARIES "${_hbn_ffmpeg_libs}")
    set(HBN_FFMPEG_DLL_DIR "${HBN_FFMPEG_ROOT}/bin" CACHE INTERNAL "Prebuilt FFmpeg DLL directory")
endif()

if(NOT FFMPEG_FOUND)
    message(FATAL_ERROR "FFmpeg not found: install vcpkg ffmpeg or set HBN_FFMPEG_ROOT")
endif()

if(HBN_FFMPEG_ROOT)
    set(_hbn_ffmpeg_tool "${HBN_FFMPEG_ROOT}/bin/ffmpeg.exe")
    if(EXISTS "${_hbn_ffmpeg_tool}")
        execute_process(
            COMMAND "${_hbn_ffmpeg_tool}" -version
            OUTPUT_VARIABLE _hbn_ffmpeg_version
            ERROR_QUIET
            RESULT_VARIABLE _hbn_ffmpeg_probe)
        if(_hbn_ffmpeg_probe EQUAL 0 AND
           _hbn_ffmpeg_version MATCHES "--enable-gpl|--enable-nonfree")
            message(WARNING
                "HBN_FFMPEG_ROOT points to a GPL/nonfree FFmpeg build. "
                "It is usable for local development but release packaging is "
                "blocked by tools/verify-ffmpeg-license.ps1; ship an LGPL build.")
        endif()
    endif()
endif()

if(NOT TARGET hbn_ffmpeg)
    add_library(hbn_ffmpeg INTERFACE)
    target_include_directories(hbn_ffmpeg SYSTEM INTERFACE ${FFMPEG_INCLUDE_DIRS})
    target_link_directories(hbn_ffmpeg INTERFACE ${FFMPEG_LIBRARY_DIRS})
    target_link_libraries(hbn_ffmpeg INTERFACE ${FFMPEG_LIBRARIES})
endif()

hbn_module_add(hbn_video
    MODULE_NAME video
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/video.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_decoder.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/video_subtitle.cpp"
    PUBLIC_INCLUDE "${PROJECT_SOURCE_DIR}/include"
    DEPS hbn_core hbn_world hbn_asset hbn_scene hbn_timeline
    PRIVATE_DEPS hbn_audio hbn_render hbn_ffmpeg)
