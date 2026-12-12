include(ExternalProject)

set(ffmpeg_source_dir "${PROJECT_SOURCE_DIR}/third_party/ffmpeg")
set(ffmpeg_binary_dir "${PROJECT_BINARY_DIR}/third_party/ffmpeg")
if(NOT EXISTS "${ffmpeg_source_dir}/configure")
    message(FATAL_ERROR "FFmpeg submodule is missing; run git submodule update --init --recursive")
endif()

find_program(FRAGMENTOY_FFMPEG_SH NAMES sh REQUIRED)
find_program(FRAGMENTOY_FFMPEG_MAKE NAMES gmake make REQUIRED)
execute_process(COMMAND "${FRAGMENTOY_FFMPEG_MAKE}" --version
    OUTPUT_VARIABLE ffmpeg_make_version RESULT_VARIABLE ffmpeg_make_result)
if(NOT ffmpeg_make_result EQUAL 0 OR NOT ffmpeg_make_version MATCHES "GNU Make")
    message(FATAL_ERROR "FFmpeg requires GNU Make")
endif()

set(ffmpeg_configure_args
    --disable-everything
    --disable-autodetect
    --disable-iconv
    --disable-programs
    --disable-doc
    --disable-checkasm
    --disable-network
    --disable-avdevice
    --disable-avfilter
    --enable-swscale
    --disable-swresample
    --disable-shared
    --enable-static
    --enable-avcodec
    --enable-avformat
    --enable-decoder=vp8,theora
    --enable-demuxer=matroska,ogg
    --enable-protocol=file)
if(MSVC)
    list(APPEND ffmpeg_configure_args --toolchain=msvc)
elseif(NOT WIN32)
    list(APPEND ffmpeg_configure_args "--cc=${CMAKE_C_COMPILER}" --enable-pic)
else()
    list(APPEND ffmpeg_configure_args "--cc=${CMAKE_C_COMPILER}")
endif()

file(MAKE_DIRECTORY "${ffmpeg_binary_dir}")
set(ffmpeg_archives)
foreach(component IN ITEMS avformat avcodec swscale avutil)
    if(MSVC)
        set(archive "${ffmpeg_binary_dir}/lib${component}/${component}.lib")
    else()
        set(archive "${ffmpeg_binary_dir}/lib${component}/lib${component}.a")
    endif()
    list(APPEND ffmpeg_archives "${archive}")
endforeach()

if(CMAKE_GENERATOR MATCHES "^(Unix|MSYS|MinGW) Makefiles$")
    # Recursive GNU Make inherits the parent's jobserver, including --parallel N.
    set(ffmpeg_build_command "$(MAKE)")
else()
    # Other generators do not expose their command-line parallelism to children.
    set(ffmpeg_build_command "${CMAKE_COMMAND}"
        "-DFFMPEG_MAKE=${FRAGMENTOY_FFMPEG_MAKE}"
        -P "${CMAKE_CURRENT_LIST_DIR}/FFmpegBuild.cmake")
endif()

ExternalProject_Add(ffmpeg
    SOURCE_DIR "${ffmpeg_source_dir}"
    BINARY_DIR "${ffmpeg_binary_dir}"
    PREFIX "${PROJECT_BINARY_DIR}/ffmpeg-external"
    DOWNLOAD_COMMAND ""
    UPDATE_COMMAND ""
    CONFIGURE_COMMAND "${FRAGMENTOY_FFMPEG_SH}" "${ffmpeg_source_dir}/configure" ${ffmpeg_configure_args}
    BUILD_COMMAND ${ffmpeg_build_command}
    BUILD_BYPRODUCTS ${ffmpeg_archives} "${ffmpeg_binary_dir}/ffbuild/config.mak"
    BUILD_ALWAYS TRUE
    INSTALL_COMMAND ""
    TEST_COMMAND "")

# FFmpeg determines its system libraries during configure. Preserve those exact
# results rather than assuming a particular platform or toolchain's libraries.
set(ffmpeg_link_response "${ffmpeg_binary_dir}/fragmentoy-system-libs.rsp")
add_custom_command(OUTPUT "${ffmpeg_link_response}"
    COMMAND "${CMAKE_COMMAND}"
        "-DFFMPEG_CONFIG=${ffmpeg_binary_dir}/ffbuild/config.mak"
        "-DFFMPEG_RESPONSE=${ffmpeg_link_response}"
        "-DFFMPEG_MSVC=${MSVC}"
        -P "${CMAKE_CURRENT_LIST_DIR}/FFmpegLink.cmake"
    DEPENDS ffmpeg "${ffmpeg_binary_dir}/ffbuild/config.mak" "${CMAKE_CURRENT_LIST_DIR}/FFmpegLink.cmake"
    VERBATIM)
add_custom_target(ffmpeg_link_metadata DEPENDS "${ffmpeg_link_response}")

add_library(fragmentoy_ffmpeg INTERFACE)
add_library(FFmpeg::Video ALIAS fragmentoy_ffmpeg)
add_dependencies(fragmentoy_ffmpeg ffmpeg_link_metadata)
target_include_directories(fragmentoy_ffmpeg SYSTEM INTERFACE "${ffmpeg_source_dir}" "${ffmpeg_binary_dir}")
target_link_libraries(fragmentoy_ffmpeg INTERFACE ${ffmpeg_archives})
if(MSVC)
    target_link_options(fragmentoy_ffmpeg INTERFACE "@${ffmpeg_link_response}")
else()
    target_link_libraries(fragmentoy_ffmpeg INTERFACE "-Wl,@${ffmpeg_link_response}")
endif()
