cmake_minimum_required(VERSION 3.20)
project(StreamLog LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Example: cmake -B build-tsan -DSTREAMLOG_SANITIZE=thread
set(STREAMLOG_SANITIZE "" CACHE STRING "Sanitizer to enable: address, undefined or thread")
if(STREAMLOG_SANITIZE)
  add_compile_options(-fsanitize=${STREAMLOG_SANITIZE} -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${STREAMLOG_SANITIZE})
endif()

find_package(Threads REQUIRED)

add_library(streamlog STATIC
  src/broker.cpp
  src/client.cpp
  src/crc32.cpp
  src/file.cpp
  src/offset_store.cpp
  src/partition.cpp
  src/protocol.cpp
  src/record.cpp
  src/segment.cpp
  src/server.cpp
)
target_include_directories(streamlog PUBLIC include)
target_compile_options(streamlog PRIVATE -Wall -Wextra)
target_link_libraries(streamlog PUBLIC Threads::Threads)

add_executable(streamlog-server src/main.cpp)
target_compile_options(streamlog-server PRIVATE -Wall -Wextra)
target_link_libraries(streamlog-server PRIVATE streamlog)

add_executable(streamlog-cli cli/client.cpp)
target_compile_options(streamlog-cli PRIVATE -Wall -Wextra)
target_link_libraries(streamlog-cli PRIVATE streamlog)

add_executable(streamlog-bench cli/bench.cpp)
target_compile_options(streamlog-bench PRIVATE -Wall -Wextra)
target_link_libraries(streamlog-bench PRIVATE streamlog)

# --- Tests -------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
  include(FetchContent)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  set(INSTALL_GTEST OFF)
  set(BUILD_GMOCK OFF)
  FetchContent_MakeAvailable(googletest)
  target_compile_options(gtest PRIVATE -w)  # not our code, not our warnings

  add_executable(test_streamlog tests/test_streamlog.cpp)
  target_compile_options(test_streamlog PRIVATE -Wall -Wextra)
  target_link_libraries(test_streamlog PRIVATE streamlog GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(test_streamlog)
endif()
