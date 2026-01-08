cmake_minimum_required(VERSION 3.20)
project(StreamLog LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

add_library(streamlog STATIC
  src/crc32.cpp
)
target_include_directories(streamlog PUBLIC include)
target_compile_options(streamlog PRIVATE -Wall -Wextra)
target_link_libraries(streamlog PUBLIC Threads::Threads)
