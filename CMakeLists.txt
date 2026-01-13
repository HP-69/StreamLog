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

# --- Tests -------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
  include(FetchContent)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  set(INSTALL_GTEST OFF)
  set(BUILD_GMOCK OFF)
  FetchContent_MakeAvailable(googletest)

  add_executable(test_streamlog tests/test_streamlog.cpp)
  target_compile_options(test_streamlog PRIVATE -Wall -Wextra)
  target_link_libraries(test_streamlog PRIVATE streamlog GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(test_streamlog)
endif()
