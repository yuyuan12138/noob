cmake_minimum_required(VERSION 3.15)

project(time_shower VERSION 1.0 LANGUAGES C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(SDL2 REQUIRED)

add_executable(time_shower src/main.c src/utils.c)

target_include_directories(time_shower PRIVATE include/)

target_link_libraries(time_shower PRIVATE SDL2::SDL2)

if (MSVC)
  target_compile_options(time_shower PRIVATE /W4)
else()
  target_compile_options(time_shower PRIVATE -Wall -Wextra -Wpedantic)
endif()
