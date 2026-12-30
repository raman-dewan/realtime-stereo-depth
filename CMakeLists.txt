cmake_minimum_required(VERSION 3.16)
project(realtime_stereo_depth VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(STEREO_NATIVE "Use all SIMD instructions of this computer's CPU" ON)
option(STEREO_WERROR "Treat compiler warnings as errors" OFF)
set(STEREO_SANITIZE "" CACHE STRING "Sanitizers to build with, for example address,undefined")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)

if(STEREO_NATIVE)
  add_compile_options(-march=native)
endif()
if(STEREO_SANITIZE)
  add_compile_options(-fsanitize=${STEREO_SANITIZE} -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${STEREO_SANITIZE})
endif()

add_library(stb STATIC third_party/stb.cpp)
target_include_directories(stb SYSTEM PUBLIC third_party)

add_library(stereo src/aggregate.cpp src/clean.cpp src/cloud.cpp src/cost.cpp src/image.cpp src/matcher.cpp
                   src/select.cpp)
target_include_directories(stereo PUBLIC include)
target_link_libraries(stereo PUBLIC Threads::Threads PRIVATE stb)
target_compile_options(stereo PUBLIC -Wall -Wextra -Wpedantic -Wshadow PRIVATE -fopenmp-simd)
if(STEREO_WERROR)
  target_compile_options(stereo PUBLIC -Werror)
endif()

add_executable(stereo_depth apps/stereo_depth.cpp)
target_link_libraries(stereo_depth PRIVATE stereo)

add_executable(stereo_bench apps/stereo_bench.cpp)
target_link_libraries(stereo_bench PRIVATE stereo)

include(CTest)
if(BUILD_TESTING AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  add_subdirectory(tests)
endif()
