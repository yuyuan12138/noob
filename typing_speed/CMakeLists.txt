cmake_minimum_required(VERSION 3.15)

project(typing_speed VERSION 1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)

add_executable(typing_speed src/main.c)

target_include_directories(typing_speed PRIVATE include/)

target_link_libraries(typing_speed PRIVATE
  SDL2::SDL2
  Threads::Threads
  "-framework ApplicationServices"
  "-framework CoreFoundation"
)

if (MSVC)
  target_compile_options(typing_speed PRIVATE /W4)
else()
  target_compile_options(typing_speed PRIVATE -Wall -Wextra -Wpedantic)
endif()
