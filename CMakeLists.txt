cmake_minimum_required(VERSION 3.24)
project(vehicle_routing_alns VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(VRP_BUILD_TESTS "Build the GoogleTest suite" ON)
option(VRP_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(VRP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(VRP_BUILD_BENCHMARKS "Build the Google Benchmark micro-benchmarks" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(FetchContent)

# HiGHS, the open-source LP/MIP solver, at a pinned release: the master problem of the branch-and-price.
# Built as a static library with its own flags and kept optimised in Debug builds, so sanitizer test runs stay fast.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(FAST_BUILD ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  highs
  GIT_REPOSITORY https://github.com/ERGO-Code/HiGHS.git
  GIT_TAG v1.11.0
  GIT_SHALLOW TRUE
  SYSTEM)
FetchContent_MakeAvailable(highs)
target_compile_options(highs PRIVATE -O2)

# Warnings and sanitizers for every target of this project.
add_library(vrp_options INTERFACE)
target_compile_options(vrp_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
                                             -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual)
if(VRP_WARNINGS_AS_ERRORS)
  target_compile_options(vrp_options INTERFACE -Werror)
endif()
if(VRP_SANITIZE)
  target_compile_options(vrp_options INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer
                                               -fno-sanitize-recover=all)
  target_link_options(vrp_options INTERFACE -fsanitize=address,undefined)
endif()

add_library(vrp src/instance.cpp src/solution.cpp src/evaluator.cpp src/route_plan.cpp src/construct.cpp
                src/local_search.cpp src/alns.cpp src/pricing.cpp src/master.cpp src/bnp.cpp)
target_include_directories(vrp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
target_link_libraries(vrp PUBLIC highs::highs Threads::Threads PRIVATE vrp_options)

add_executable(vrp_cli apps/vrp_cli.cpp)
set_target_properties(vrp_cli PROPERTIES OUTPUT_NAME vrp)
target_link_libraries(vrp_cli PRIVATE vrp vrp_options)

if(VRP_BUILD_TESTS)
  enable_testing()
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
    GIT_SHALLOW TRUE
    FIND_PACKAGE_ARGS NAMES GTest)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  add_subdirectory(tests)
endif()

if(VRP_BUILD_BENCHMARKS)
  FetchContent_Declare(
    benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.1
    GIT_SHALLOW TRUE
    FIND_PACKAGE_ARGS NAMES benchmark)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(benchmark)
  add_subdirectory(bench)
endif()
