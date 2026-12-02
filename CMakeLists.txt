cmake_minimum_required(VERSION 4.4)
project(fragmentoy)

set(CMAKE_CXX_STANDARD 20)

add_executable(fragmentoy main.cpp)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(fragmentoy PRIVATE -Wall -Wextra -Werror -pedantic)
endif()
