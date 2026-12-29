cmake_minimum_required(VERSION 3.22.1)
project(pt-bench LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The NDK build is a command-line binary: the engine without Oboe and without the app's shell. The
# compiler still defines __ANDROID__ and the engine keeps its aarch64 flags.
set(ANDROID OFF)
add_subdirectory(../../native native EXCLUDE_FROM_ALL)

add_executable(pt-bench bench.cpp)
target_link_libraries(pt-bench PRIVATE songcore)
# The sequencer headers compiled here round as songcore does.
if(MSVC)
    target_compile_options(pt-bench PRIVATE /fp:precise)
else()
    target_compile_options(pt-bench PRIVATE -fno-fast-math -ffp-contract=off)
endif()
option(PT_BENCH_STATIC "Link pt-bench statically" OFF)
if(PT_BENCH_STATIC)
    target_link_options(pt-bench PRIVATE -static)
    # A static glibc binary needs the whole of libpthread, or std::thread's weak symbols stay empty.
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
        target_link_libraries(pt-bench PRIVATE -Wl,--whole-archive pthread -Wl,--no-whole-archive)
    endif()
endif()
