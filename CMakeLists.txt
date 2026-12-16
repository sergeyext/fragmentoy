cmake_minimum_required(VERSION 3.25...4.4)
project(fragmentoy)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(FT_X11 "ON" CACHE STRING "X11 support: ON, OFF, or AUTO")
    set(FT_WAYLAND "AUTO" CACHE STRING "Wayland support: ON, OFF, or AUTO")
    set_property(CACHE FT_X11 FT_WAYLAND PROPERTY STRINGS ON OFF AUTO)
    foreach(backend IN ITEMS X11 WAYLAND)
        if(NOT FT_${backend} MATCHES "^(ON|OFF|AUTO)$")
            message(FATAL_ERROR "FT_${backend} must be ON, OFF, or AUTO (got '${FT_${backend}}')")
        endif()
    endforeach()

    set(fragmentoy_x11_available OFF)
    if(NOT FT_X11 STREQUAL "OFF")
        find_package(X11 QUIET)
        if(X11_FOUND AND X11_Xrandr_INCLUDE_PATH AND X11_Xinerama_INCLUDE_PATH
            AND X11_Xkb_INCLUDE_PATH AND X11_Xcursor_INCLUDE_PATH
            AND X11_Xi_INCLUDE_PATH AND X11_Xshape_INCLUDE_PATH)
            set(fragmentoy_x11_available ON)
        endif()
    endif()

    set(fragmentoy_wayland_available OFF)
    if(NOT FT_WAYLAND STREQUAL "OFF")
        find_program(FRAGMENTOY_WAYLAND_SCANNER NAMES wayland-scanner)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(FRAGMENTOY_WAYLAND_DEPS QUIET
                wayland-client>=0.2.7 wayland-cursor>=0.2.7 wayland-egl>=0.2.7 xkbcommon>=0.5.0)
        endif()
        if(FRAGMENTOY_WAYLAND_SCANNER AND FRAGMENTOY_WAYLAND_DEPS_FOUND)
            set(fragmentoy_wayland_available ON)
        endif()
    endif()

    foreach(backend IN ITEMS X11 WAYLAND)
        string(TOLOWER "${backend}" backend_lower)
        if(FT_${backend} STREQUAL "ON" AND NOT fragmentoy_${backend_lower}_available)
            if(backend STREQUAL "X11")
                message(FATAL_ERROR "FT_X11=ON requires X11 development libraries and headers for X11, RandR, Xinerama, XKB, Xcursor, XInput and Xext")
            else()
                message(FATAL_ERROR "FT_WAYLAND=ON requires wayland-scanner and development packages for wayland-client, wayland-cursor, wayland-egl and xkbcommon")
            endif()
        endif()
        set(fragmentoy_${backend_lower}_enabled ${fragmentoy_${backend_lower}_available})
        message(STATUS "Fragmentoy ${backend} support: ${fragmentoy_${backend_lower}_enabled} (FT_${backend}=${FT_${backend}})")
    endforeach()
    if(NOT fragmentoy_x11_enabled AND NOT fragmentoy_wayland_enabled)
        message(FATAL_ERROR "No Linux window backend enabled; enable FT_X11 or FT_WAYLAND and install its development dependencies")
    endif()
    set(GLFW_BUILD_X11 ${fragmentoy_x11_enabled})
    set(NFD_X11 ${fragmentoy_x11_enabled})
    set(GLFW_BUILD_WAYLAND ${fragmentoy_wayland_enabled})
    set(NFD_WAYLAND ${fragmentoy_wayland_enabled})
endif()

include(CTest)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libraries" FORCE)
set(GLFW_LIBRARY_TYPE STATIC CACHE STRING "Build GLFW as a static library" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_SDL2_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_SDL3_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_BUILD_GLFW3_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
set(glew-cmake_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(glew-cmake_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ONLY_LIBS ON CACHE BOOL "" FORCE)
set(CXXMCP_ENABLE_HTTP ON CACHE BOOL "" FORCE)
set(CXXMCP_BUILD_SDK OFF CACHE BOOL "" FORCE)
set(CXXMCP_BUILD_CLIENT OFF CACHE BOOL "" FORCE)
set(CXXMCP_BUILD_SERVER ON CACHE BOOL "" FORCE)
set(CXXMCP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CXXMCP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_INSTALL OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_EXTRA_NODES ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_LIBVORBIS ON CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_LIBOPUS ON CACHE BOOL "" FORCE)
if(fragmentoy_wayland_enabled)
    find_package(Git REQUIRED)
    include(cmake/PatchGlfw.cmake)
    set(glfw_staged_source "${CMAKE_CURRENT_BINARY_DIR}/patched-glfw")
    fragmentoy_patch_glfw("${CMAKE_CURRENT_SOURCE_DIR}/third_party/glfw" "${glfw_staged_source}")
    add_subdirectory("${glfw_staged_source}" third_party/glfw EXCLUDE_FROM_ALL)
else()
    add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)
endif()
add_subdirectory(third_party/glew-cmake EXCLUDE_FROM_ALL)
block()
    # NFDe targets an older CMake policy and otherwise ignores normal option values.
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NFD_WAYLAND)
        # NFDe expects its nested protocol submodule in its source tree. The staged
        # XML comes from its pinned wayland-protocols commit 88223018d1b578d0d8869866da66d9608e05f928.
        set(nfd_staged_source "${CMAKE_CURRENT_BINARY_DIR}/nativefiledialog-source")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/wayland/xdg-foreign-unstable-v1.xml"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nativefiledialog-extended/CMakeLists.txt"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nativefiledialog-extended/src/CMakeLists.txt")
        file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nativefiledialog-extended/CMakeLists.txt"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nativefiledialog-extended/src"
            DESTINATION "${nfd_staged_source}")
        file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/cmake/wayland/xdg-foreign-unstable-v1.xml"
            DESTINATION "${nfd_staged_source}/3ps/wayland-protocols/unstable/xdg-foreign")
        add_subdirectory("${nfd_staged_source}" third_party/nativefiledialog-extended EXCLUDE_FROM_ALL)
    else()
        add_subdirectory(third_party/nativefiledialog-extended EXCLUDE_FROM_ALL)
    endif()
endblock()
add_subdirectory(third_party/json EXCLUDE_FROM_ALL)
add_subdirectory(third_party/angle EXCLUDE_FROM_ALL)

find_package(Git REQUIRED)

# Keep these pins in sync with glslang's known_good.json.
# SPIRV-Tools consumes headers directly from our separate shallow submodule.
block()
    set(SPIRV-Headers_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/spirv-headers")
    set(SPIRV_SKIP_EXECUTABLES ON CACHE BOOL "" FORCE)
    set(SPIRV_SKIP_TESTS ON CACHE BOOL "" FORCE)
    set(SKIP_SPIRV_TOOLS_INSTALL ON CACHE BOOL "" FORCE)
    set(SPIRV_TOOLS_BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(SPIRV_BUILD_COMPRESSION OFF CACHE BOOL "" FORCE)
    set(SPIRV_BUILD_FUZZER OFF CACHE BOOL "" FORCE)
    set(SPIRV_BUILD_LIBFUZZER_TARGETS OFF CACHE BOOL "" FORCE)
    set(SPIRV_TOOLS_USE_MIMALLOC OFF CACHE BOOL "" FORCE)
    set(SPIRV_TOOLS_USE_MIMALLOC_IN_STATIC_BUILD OFF CACHE BOOL "" FORCE)
    set(SPIRV_WERROR OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/spirv-tools EXCLUDE_FROM_ALL SYSTEM)

    set(BUILD_EXTERNAL OFF)
    set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
    set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
    set(ENABLE_GLSLANG_JS OFF CACHE BOOL "" FORCE)
    set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
    set(ENABLE_SPIRV ON CACHE BOOL "" FORCE)
    # Optimization will be an explicit, separate stage using SPIRV-Tools.
    set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
    include(cmake/PatchGlslang.cmake)
    set(glslang_staged_source "${CMAKE_CURRENT_BINARY_DIR}/patched-glslang")
    fragmentoy_patch_glslang("${CMAKE_CURRENT_SOURCE_DIR}/third_party/glslang" "${glslang_staged_source}")
    add_subdirectory("${glslang_staged_source}" third_party/glslang EXCLUDE_FROM_ALL SYSTEM)
endblock()
add_subdirectory(third_party/miniaudio EXCLUDE_FROM_ALL SYSTEM)
# Upstream's common options carry the platform link dependencies, but the
# miniaudio library itself does not link them in version 0.11.26.
target_link_libraries(miniaudio PRIVATE miniaudio_common_options)
add_subdirectory(third_party/cxxmcp EXCLUDE_FROM_ALL SYSTEM)
# Both copies report JSON 3.12 but have incompatible internal layouts. Use the
# project's pinned headers everywhere in the executable, including the SDK.
target_include_directories(mcp_core BEFORE INTERFACE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/json/include>")
target_include_directories(mcp_protocol BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/json/include")
target_include_directories(mcp_server BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/json/include")
if(BUILD_TESTING)
    add_executable(fragmentoy_sound_schedule_tests tests/SoundScheduleTest.cpp src/App/SoundSchedule.cpp)
    target_include_directories(fragmentoy_sound_schedule_tests PRIVATE src)
    target_link_libraries(fragmentoy_sound_schedule_tests PRIVATE GTest::gtest_main)
    add_test(NAME fragmentoy_sound_schedule_tests COMMAND fragmentoy_sound_schedule_tests)

    add_subdirectory(third_party/googletest EXCLUDE_FROM_ALL)
endif()

set(libgit2_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libgit2")
set(libgit2_build_source_dir "${CMAKE_CURRENT_BINARY_DIR}/patched-libgit2")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${libgit2_source_dir}/CMakeLists.txt")
file(COPY "${libgit2_source_dir}/" DESTINATION "${libgit2_build_source_dir}"
    PATTERN ".git" EXCLUDE PATTERN "tests" EXCLUDE)
file(READ "${libgit2_source_dir}/CMakeLists.txt" libgit2_cmake)
set(libgit2_minimum "cmake_minimum_required(VERSION 3.5.1)")
string(FIND "${libgit2_cmake}" "${libgit2_minimum}" libgit2_minimum_offset)
if(libgit2_minimum_offset EQUAL -1)
    message(FATAL_ERROR "Cannot update libgit2 CMake compatibility: expected version declaration not found")
endif()
string(REPLACE "${libgit2_minimum}" "cmake_minimum_required(VERSION 3.5.1...3.10)"
    libgit2_cmake "${libgit2_cmake}")
file(WRITE "${libgit2_build_source_dir}/CMakeLists.txt" "${libgit2_cmake}")

# Local Git access only; keep libgit2's generic CMake options scoped to its subtree.
get_property(fragmentoy_c_standard_cached CACHE CMAKE_C_STANDARD PROPERTY TYPE SET)
block()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
    # Prevent libgit2 from placing its C90 default in the shared cache.
    set(CMAKE_C_STANDARD 99)
    set(BUILD_TESTS OFF)
    set(BUILD_CLI OFF)
    set(BUILD_EXAMPLES OFF)
    set(USE_SSH OFF)
    set(USE_HTTPS OFF)
    set(USE_NTLMCLIENT OFF)
    set(USE_BUNDLED_ZLIB ON)
    set(REGEX_BACKEND builtin)
    if(MSVC)
        # Match the application's default dynamic MSVC runtime.
        set(STATIC_CRT OFF)
    endif()
    add_subdirectory("${libgit2_build_source_dir}" third_party/libgit2 EXCLUDE_FROM_ALL SYSTEM)
endblock()
if(NOT fragmentoy_c_standard_cached)
    unset(CMAKE_C_STANDARD CACHE)
endif()
# The upstream package target includes the complete static archive, not just
# the libgit2 object library. Its generated public headers are in the build tree.
target_compile_definitions(libgit2package INTERFACE GIT_STATIC)
target_include_directories(libgit2package SYSTEM INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/third_party/libgit2/include>")

add_library(imgui STATIC
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
    third_party/imgui/misc/cpp/imgui_stdlib.cpp)
target_include_directories(imgui PUBLIC third_party/imgui third_party/imgui/backends third_party/imgui/misc/cpp)
target_link_libraries(imgui PUBLIC glfw)

set(text_editor_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ImGuiColorTextEdit")
set(text_editor_build_dir "${CMAKE_CURRENT_BINARY_DIR}/patched-text-editor")
set(text_editor_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ImGuiColorTextEdit-annotations.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${text_editor_source_dir}/TextEditor.cpp" "${text_editor_source_dir}/TextEditor.h" "${text_editor_patch}")
file(MAKE_DIRECTORY "${text_editor_build_dir}")
foreach(text_editor_file IN ITEMS TextEditor.cpp TextEditor.h)
    file(READ "${text_editor_source_dir}/${text_editor_file}" text_editor_contents)
    file(WRITE "${text_editor_build_dir}/${text_editor_file}" "${text_editor_contents}")
endforeach()
file(READ "${text_editor_patch}" text_editor_contents)
file(WRITE "${text_editor_build_dir}/annotations.patch" "${text_editor_contents}")
execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --no-index --unsafe-paths "${text_editor_build_dir}/annotations.patch"
    WORKING_DIRECTORY "${text_editor_build_dir}"
    RESULT_VARIABLE text_editor_patch_result
    ERROR_VARIABLE text_editor_patch_error)
if(NOT text_editor_patch_result EQUAL 0)
    message(FATAL_ERROR "Cannot apply text editor patch: ${text_editor_patch_error}")
endif()
file(STRINGS "${text_editor_build_dir}/TextEditor.h" text_editor_patch_marker REGEX "SetAnnotationRows")
if(NOT text_editor_patch_marker)
    message(FATAL_ERROR "Text editor patch was not applied")
endif()

add_library(imgui_text_editor STATIC "${text_editor_build_dir}/TextEditor.cpp")
target_include_directories(imgui_text_editor PUBLIC "${text_editor_build_dir}" PRIVATE "${text_editor_source_dir}")
target_link_libraries(imgui_text_editor PUBLIC imgui)

add_library(stb STATIC third_party/stb/stb.cpp)
target_include_directories(stb PUBLIC third_party/stb)

add_library(fragmentoy_project STATIC
    src/Project/AtomicFile.cpp
    src/Project/AtomicFile.hpp
    src/Project/Project.hpp
    src/Project/ProjectFile.cpp
    src/Project/ProjectFile.hpp
    src/Project/ProjectPaths.cpp
    src/Project/ProjectPaths.hpp
    src/Project/ShadertoyImport.cpp
    src/Project/ShadertoyImport.hpp)
target_include_directories(fragmentoy_project PUBLIC src)
target_link_libraries(fragmentoy_project PRIVATE nlohmann_json::nlohmann_json)

add_library(fragmentoy_browser_bridge STATIC src/BrowserBridge/Server.cpp src/BrowserBridge/Server.hpp)
target_include_directories(fragmentoy_browser_bridge PUBLIC src PRIVATE third_party/cxxmcp/third_party/httplib)
find_package(Threads REQUIRED)
target_link_libraries(fragmentoy_browser_bridge PRIVATE nlohmann_json::nlohmann_json Threads::Threads
    $<$<PLATFORM_ID:Windows>:ws2_32>)

add_library(fragmentoy_git STATIC src/Git/GitRepository.cpp src/Git/GitRepository.hpp src/Git/LineDiff.cpp src/Git/LineDiff.hpp)
target_include_directories(fragmentoy_git PUBLIC src)
target_link_libraries(fragmentoy_git PRIVATE libgit2package)

set(fragmentoy_render_sources src/Assets/ChannelAssets.cpp src/Render/ImageRenderer.cpp src/Render/FrameTimeAverage.cpp src/Render/ExplicitUniformLocations.cpp src/Render/ShaderPreparation.cpp src/Render/ShaderPreparationWorker.cpp)
add_library(fragmentoy_application STATIC
    src/Audio/AudioOutput.cpp
    src/App/Application.cpp
    src/App/ShaderFailureDump.cpp
    src/App/CompilationState.cpp
    src/App/CommandLine.cpp
    src/Video/VideoStreams.cpp
    src/App/ApplicationSettings.cpp
    src/App/BrowserImport.cpp
    src/App/GitGutter.cpp
    src/App/McpRuntime.cpp
    src/App/ProjectOperations.cpp
    src/App/SoundPlayback.cpp
    src/App/SoundSchedule.cpp
    src/Mcp/Dispatcher.cpp
    src/Mcp/OptionalTool.cpp
    src/Mcp/BufferImage.cpp
    src/Mcp/Service.cpp
    src/App/Playback.cpp
    src/App/ProjectSession.cpp
    src/App/ProjectFileWatcher.cpp
    src/App/ExternalChanges.cpp
    src/Platform/ChannelThumbnails.cpp
    src/Platform/Desktop.cpp
    src/Platform/ResourcePaths.cpp
    src/Platform/FramebufferCapture.cpp
    src/Ui/ChannelDrag.cpp
    src/Ui/CompilationProgress.cpp
    src/Ui/ChannelLayout.cpp
    src/Ui/ChannelPicker.cpp
    src/Ui/CompilationConsole.cpp
    src/Ui/GutterGeometry.cpp
	src/Ui/ShaderEditor.cpp
    src/Ui/Workspace.cpp
    src/Ui/PlaybackMetric.cpp
    src/Ui/SpirvOptionsMenu.cpp
    ${fragmentoy_render_sources})
target_link_libraries(fragmentoy_application PUBLIC fragmentoy_browser_bridge fragmentoy_project fragmentoy_git glfw libglew_static imgui_text_editor nfd::nfd stb cxxmcp::server nlohmann_json::nlohmann_json)
target_link_libraries(fragmentoy_application PRIVATE miniaudio angle_translator)
target_include_directories(fragmentoy_application PRIVATE third_party/cxxopts)
target_link_libraries(fragmentoy_application PRIVATE glslang::glslang glslang::glslang-default-resource-limits SPIRV-Tools-opt)
if(WIN32)
    target_compile_definitions(fragmentoy_application PRIVATE NOMINMAX)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(GLFW_BUILD_X11)
        target_compile_definitions(fragmentoy_application PRIVATE GLFW_EXPOSE_NATIVE_X11)
    endif()
    if(GLFW_BUILD_WAYLAND AND NFD_WAYLAND)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(FRAGMENTOY_WAYLAND REQUIRED wayland-client)
        target_include_directories(fragmentoy_application SYSTEM PRIVATE ${FRAGMENTOY_WAYLAND_INCLUDE_DIRS})
        target_compile_definitions(fragmentoy_application PRIVATE GLFW_EXPOSE_NATIVE_WAYLAND)
    endif()
endif()

include(cmake/FFmpeg.cmake)
add_library(fragmentoy_video STATIC src/Video/VideoDecoder.cpp src/Video/VideoQueue.cpp src/Video/VideoTiming.cpp)
target_include_directories(fragmentoy_video PUBLIC src)
target_link_libraries(fragmentoy_video PRIVATE FFmpeg::Video Threads::Threads)
target_link_libraries(fragmentoy_application PRIVATE fragmentoy_video)
add_executable(fragmentoy main.cpp)
target_link_libraries(fragmentoy PRIVATE fragmentoy_application angle_translator)
target_include_directories(fragmentoy PRIVATE third_party/cxxopts)
add_custom_target(fragmentoy_resources
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources
        -DDESTINATION=$<TARGET_FILE_DIR:fragmentoy>/resources -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyResources.cmake
    VERBATIM)
add_dependencies(fragmentoy fragmentoy_resources)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(fragmentoy PRIVATE -Wall -Wextra -Werror -pedantic)
    target_compile_options(fragmentoy_application PRIVATE -Wall -Wextra -Werror -pedantic)
    target_compile_options(fragmentoy_project PRIVATE -Wall -Wextra -Werror -pedantic)
    target_compile_options(fragmentoy_git PRIVATE -Wall -Wextra -Werror -pedantic)
    if(SANITIZE)
        target_compile_options(fragmentoy PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_compile_options(fragmentoy_application PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_compile_options(fragmentoy_project PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_compile_options(fragmentoy_git PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(fragmentoy_application INTERFACE -fsanitize=address,undefined)
        target_link_options(fragmentoy_project INTERFACE -fsanitize=address,undefined)
        target_link_options(fragmentoy_git INTERFACE -fsanitize=address,undefined)
        target_compile_definitions(fragmentoy_application PRIVATE FRAGMENTOY_UBSAN_ENABLED)
    endif()
elseif(SANITIZE)
    message(FATAL_ERROR "SANITIZE requires GCC or Clang")
endif()

if(BUILD_TESTING)
    add_executable(fragmentoy_video_tests tests/VideoTest.cpp)
    target_compile_definitions(fragmentoy_video_tests PRIVATE FRAGMENTOY_RESOURCES="${CMAKE_CURRENT_SOURCE_DIR}/resources" FRAGMENTOY_VIDEO_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    target_link_libraries(fragmentoy_video_tests PRIVATE fragmentoy_video GTest::gtest_main)
    add_test(NAME fragmentoy_video_tests COMMAND fragmentoy_video_tests)
    set_tests_properties(fragmentoy_video_tests PROPERTIES TIMEOUT 30)

    add_executable(fragmentoy_ffmpeg_tests tests/FFmpegTest.cpp)
    target_link_libraries(fragmentoy_ffmpeg_tests PRIVATE FFmpeg::Video)
    add_test(NAME fragmentoy_ffmpeg_tests COMMAND fragmentoy_ffmpeg_tests)

    add_executable(fragmentoy_browser_bridge_tests tests/BrowserBridgeTest.cpp)
    target_include_directories(fragmentoy_browser_bridge_tests PRIVATE third_party/cxxmcp/third_party/httplib)
    target_link_libraries(fragmentoy_browser_bridge_tests PRIVATE fragmentoy_browser_bridge GTest::gtest_main nlohmann_json::nlohmann_json)
    add_test(NAME fragmentoy_browser_bridge_tests COMMAND fragmentoy_browser_bridge_tests)
    set_tests_properties(fragmentoy_browser_bridge_tests PROPERTIES TIMEOUT 15)

    add_executable(fragmentoy_audio_tests src/Audio/AudioOutput.cpp tests/AudioOutputTest.cpp)
    target_include_directories(fragmentoy_audio_tests PRIVATE src)
    target_link_libraries(fragmentoy_audio_tests PRIVATE miniaudio GTest::gtest_main)
    add_test(NAME fragmentoy_audio_tests COMMAND fragmentoy_audio_tests)

    add_executable(fragmentoy_project_integration_tests tests/ProjectIntegration.cpp tests/ProjectIntegrationTest.cpp
        tests/AnalyticalProjectTest.cpp tests/TextureProjectTest.cpp tests/SoundProjectTest.cpp)
    target_compile_definitions(fragmentoy_project_integration_tests PRIVATE
        FRAGMENTOY_TEST_PROJECTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/projects"
        FRAGMENTOY_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
        FRAGMENTOY_TEST_ARTIFACTS="${CMAKE_CURRENT_BINARY_DIR}/test_artifacts")
    target_link_libraries(fragmentoy_project_integration_tests PRIVATE fragmentoy_application stb GTest::gtest_main)
    add_test(NAME fragmentoy_project_integration_tests COMMAND fragmentoy_project_integration_tests)

    add_executable(fragmentoy_application_tests tests/AutomatedApplicationTest.cpp tests/ShaderFailureDumpTest.cpp)
    target_compile_definitions(fragmentoy_application_tests PRIVATE FRAGMENTOY_TEST_PROJECTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/projects")
    target_link_libraries(fragmentoy_application_tests PRIVATE fragmentoy_application GTest::gtest_main)
    add_dependencies(fragmentoy_application_tests fragmentoy_resources)
    add_dependencies(fragmentoy_project_integration_tests fragmentoy_resources)
    add_test(NAME fragmentoy_application_tests COMMAND fragmentoy_application_tests)
    add_test(NAME fragmentoy_portable_tests COMMAND ${CMAKE_COMMAND}
        -DTEST_EXECUTABLE=$<TARGET_FILE:fragmentoy_application_tests>
        -DRESOURCES=${CMAKE_CURRENT_SOURCE_DIR}/resources
        -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/portable-test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/PortableResources.cmake)

    add_executable(fragmentoy_git_tests tests/GitRepositoryTest.cpp tests/LineDiffTest.cpp
        tests/GitGutterTest.cpp src/App/GitGutter.cpp)
    target_link_libraries(fragmentoy_git_tests PRIVATE fragmentoy_git libgit2package GTest::gtest_main)
    if(SANITIZE)
        target_compile_options(fragmentoy_git_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    endif()
    add_test(NAME fragmentoy_incremental_resources COMMAND ${CMAKE_COMMAND}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DBUILD=${CMAKE_CURRENT_BINARY_DIR}
        -DDESTINATION=$<TARGET_FILE_DIR:fragmentoy>/resources -DEXECUTABLE=$<TARGET_FILE:fragmentoy>
        -DCONFIG=$<CONFIG>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/IncrementalResources.cmake)
    set_tests_properties(fragmentoy_incremental_resources PROPERTIES RUN_SERIAL TRUE)

    add_test(NAME fragmentoy_git_tests COMMAND fragmentoy_git_tests)

    add_executable(fragmentoy_mcp_tests tests/McpServiceTest.cpp tests/McpDispatcherTest.cpp tests/McpRuntimeTest.cpp src/App/McpRuntime.cpp src/Mcp/OptionalTool.cpp src/Mcp/Service.cpp src/Mcp/Dispatcher.cpp src/Mcp/BufferImage.cpp)
    target_include_directories(fragmentoy_mcp_tests PRIVATE src "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cxxmcp/third_party/httplib")
    target_link_libraries(fragmentoy_mcp_tests PRIVATE fragmentoy_browser_bridge stb cxxmcp::server GTest::gtest_main)
    add_test(NAME fragmentoy_mcp_tests COMMAND fragmentoy_mcp_tests)
    set_tests_properties(fragmentoy_mcp_tests PROPERTIES TIMEOUT 15)

    add_executable(fragmentoy_keyboard_tests tests/KeyboardTest.cpp tests/PlaybackInputTest.cpp src/App/Playback.cpp)
    target_include_directories(fragmentoy_keyboard_tests PRIVATE src)
    target_link_libraries(fragmentoy_keyboard_tests PRIVATE glfw GTest::gtest_main)
    add_test(NAME fragmentoy_keyboard_tests COMMAND fragmentoy_keyboard_tests)

    add_executable(fragmentoy_editor_tests tests/FrameTimeAverageTest.cpp src/Render/FrameTimeAverage.cpp tests/CompilationProgressTest.cpp src/App/CompilationState.cpp src/Ui/CompilationProgress.cpp tests/CompilationConsoleTest.cpp tests/PlaybackMetricTest.cpp src/Ui/PlaybackMetric.cpp src/Ui/CompilationConsole.cpp src/Ui/SpirvOptionsMenu.cpp tests/ShaderEditorLayoutTest.cpp tests/ChannelLayoutTest.cpp src/Ui/ChannelDrag.cpp src/Ui/ChannelLayout.cpp src/Ui/GutterGeometry.cpp)
    target_include_directories(fragmentoy_editor_tests PRIVATE src)
    target_link_libraries(fragmentoy_editor_tests PRIVATE imgui_text_editor GTest::gtest_main)
    add_test(NAME fragmentoy_editor_tests COMMAND fragmentoy_editor_tests)

    add_executable(fragmentoy_project_tests tests/ApplicationSettingsTest.cpp tests/CommandLineTest.cpp src/App/ApplicationSettings.cpp src/App/CommandLine.cpp tests/ChannelAssetsTest.cpp tests/ProjectFileTest.cpp tests/ShadertoyImportTest.cpp tests/BrowserImportTest.cpp tests/BrowserBridgeImportTest.cpp src/App/BrowserImport.cpp tests/ProjectOperationsTest.cpp src/App/ProjectOperations.cpp src/App/ProjectSession.cpp tests/ProjectFileWatcherTest.cpp src/App/ProjectFileWatcher.cpp tests/ExternalChangesTest.cpp src/App/ExternalChanges.cpp src/Assets/ChannelAssets.cpp)
    target_include_directories(fragmentoy_project_tests PRIVATE src third_party/cxxopts third_party/cxxmcp/third_party/httplib)
    target_compile_definitions(fragmentoy_project_tests PRIVATE FRAGMENTOY_RESOURCES="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    target_link_libraries(fragmentoy_project_tests PRIVATE fragmentoy_browser_bridge stb cxxmcp::server nlohmann_json::nlohmann_json)
    target_link_libraries(fragmentoy_project_tests PRIVATE fragmentoy_project fragmentoy_video GTest::gtest_main)
    add_test(NAME fragmentoy_project_tests COMMAND fragmentoy_project_tests)

    add_executable(fragmentoy_uniform_location_tests tests/ExplicitUniformLocationsTest.cpp src/Render/ExplicitUniformLocations.cpp)
    target_include_directories(fragmentoy_uniform_location_tests PRIVATE src)
    target_link_libraries(fragmentoy_uniform_location_tests PRIVATE GTest::gtest_main)
    add_test(NAME fragmentoy_uniform_location_tests COMMAND fragmentoy_uniform_location_tests)

    add_executable(fragmentoy_shader_preparation_tests tests/ShaderPreparationTest.cpp tests/ShaderPreparationWorkerTest.cpp
        src/Render/ShaderPreparation.cpp src/Render/ShaderPreparationWorker.cpp src/Render/ExplicitUniformLocations.cpp)
    target_include_directories(fragmentoy_shader_preparation_tests PRIVATE src)
    target_link_libraries(fragmentoy_shader_preparation_tests PRIVATE angle_translator glslang::glslang glslang::glslang-default-resource-limits SPIRV-Tools-opt GTest::gtest_main)
    add_test(NAME fragmentoy_shader_preparation_tests COMMAND fragmentoy_shader_preparation_tests)

    add_executable(fragmentoy_gpu_tests tests/ImageRendererTest.cpp src/Platform/FramebufferCapture.cpp src/Platform/ChannelThumbnails.cpp
        src/App/SoundPlayback.cpp src/App/SoundSchedule.cpp src/Audio/AudioOutput.cpp ${fragmentoy_render_sources})
    target_include_directories(fragmentoy_gpu_tests PRIVATE src)
    target_compile_definitions(fragmentoy_gpu_tests PRIVATE FRAGMENTOY_RESOURCES="${CMAKE_CURRENT_SOURCE_DIR}/resources")
    target_link_libraries(fragmentoy_gpu_tests PRIVATE glfw libglew_static stb miniaudio angle_translator glslang::glslang glslang::glslang-default-resource-limits SPIRV-Tools-opt GTest::gtest_main nlohmann_json::nlohmann_json)
    add_test(NAME fragmentoy_gpu_tests COMMAND fragmentoy_gpu_tests)
endif()
