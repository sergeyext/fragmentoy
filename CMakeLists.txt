cmake_minimum_required(VERSION 4.4)
project(fragmentoy)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

add_executable(fragmentoy main.cpp)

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
