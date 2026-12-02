cmake_minimum_required(VERSION 4.4)
project(fragmentoy)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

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
add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)
add_subdirectory(third_party/glew-cmake EXCLUDE_FROM_ALL)
add_subdirectory(third_party/nativefiledialog-extended EXCLUDE_FROM_ALL)
add_subdirectory(third_party/json EXCLUDE_FROM_ALL)
if(BUILD_TESTING)
    add_subdirectory(third_party/googletest EXCLUDE_FROM_ALL)
endif()

add_library(imgui STATIC
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC third_party/imgui third_party/imgui/backends)
target_link_libraries(imgui PUBLIC glfw)

add_library(imgui_text_editor STATIC third_party/ImGuiColorTextEdit/TextEditor.cpp)
target_include_directories(imgui_text_editor PUBLIC third_party/ImGuiColorTextEdit)
target_link_libraries(imgui_text_editor PUBLIC imgui)

add_library(stb STATIC third_party/stb/stb.cpp)
target_include_directories(stb PUBLIC third_party/stb)

add_executable(fragmentoy main.cpp)
target_link_libraries(fragmentoy PRIVATE glfw libglew_static imgui_text_editor nfd::nfd nlohmann_json::nlohmann_json stb)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(fragmentoy PRIVATE -Wall -Wextra -Werror -pedantic)
    if(SANITIZE)
        target_compile_options(fragmentoy PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(fragmentoy PRIVATE -fsanitize=address,undefined)
        target_compile_definitions(fragmentoy PRIVATE FRAGMENTOY_UBSAN_ENABLED)
    endif()
elseif(SANITIZE)
    message(FATAL_ERROR "SANITIZE requires GCC or Clang")
endif()
