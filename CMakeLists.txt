cmake_minimum_required(VERSION 3.16)
project(ForgeAlloc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Usage: -DSANITIZER=address,undefined   or   -DSANITIZER=thread
set(SANITIZER "" CACHE STRING "Sanitizers to enable (address,undefined | thread)")
option(FORGEALLOC_BUILD_TESTS "Build the test suite" ON)
option(FORGEALLOC_BUILD_BENCH "Build the benchmark" ON)

add_compile_options(-Wall -Wextra -Wpedantic)
if(SANITIZER)
  add_compile_options(-fsanitize=${SANITIZER} -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=${SANITIZER})
endif()

find_package(Threads REQUIRED)

set(FF_SOURCES
  src/allocator.cpp
  src/os_mem.cpp
  src/central_pool.cpp
  src/debug.cpp)

# Fast library: no debug checks. Used by the benchmark.
add_library(forgealloc STATIC ${FF_SOURCES})
target_include_directories(forgealloc PUBLIC include PRIVATE src)
target_link_libraries(forgealloc PUBLIC Threads::Threads)

# Checked library: double-free / invalid-free / leak detection enabled.
add_library(forgealloc_debug STATIC ${FF_SOURCES})
target_include_directories(forgealloc_debug PUBLIC include PRIVATE src)
target_compile_definitions(forgealloc_debug PUBLIC FORGEALLOC_DEBUG=1)
target_link_libraries(forgealloc_debug PUBLIC Threads::Threads)

if(FORGEALLOC_BUILD_TESTS)
  enable_testing()
  set(FF_TEST_SOURCES
    tests/test_main.cpp
    tests/test_core.cpp
    tests/test_threads.cpp
    tests/test_stl.cpp
    tests/test_debug.cpp)

  add_executable(ff_tests_debug ${FF_TEST_SOURCES})
  target_link_libraries(ff_tests_debug PRIVATE forgealloc_debug)
  add_test(NAME tests_debug COMMAND ff_tests_debug)

  add_executable(ff_tests_release ${FF_TEST_SOURCES})
  target_link_libraries(ff_tests_release PRIVATE forgealloc)
  add_test(NAME tests_release COMMAND ff_tests_release)
endif()

if(FORGEALLOC_BUILD_BENCH)
  add_executable(ff_bench bench/bench.cpp)
  target_link_libraries(ff_bench PRIVATE forgealloc)
endif()
