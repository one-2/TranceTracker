cmake_minimum_required(VERSION 3.22.1)
project(pt-bench LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The NDK build is a command-line binary: the engine without Oboe and without the app's shell. The
# compiler still defines __ANDROID__ and the engine keeps its aarch64 flags.
set(ANDROID OFF)
# Another tree's native/ gives compare.py the other side of an audio byte compare.
set(PT_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../native" CACHE PATH "the native/ tree under test")
add_subdirectory("${PT_NATIVE_DIR}" native EXCLUDE_FROM_ALL)

add_executable(pt-bench bench.cpp android-log.cpp)
add_executable(render_ptp EXCLUDE_FROM_ALL ../tests/render_ptp.cpp android-log.cpp)
add_executable(pt-tabletop-load EXCLUDE_FROM_ALL tabletop_load.cpp android-log.cpp)
option(PT_BENCH_STATIC "Link pt-bench statically" OFF)
foreach(tool pt-bench render_ptp pt-tabletop-load)
    target_link_libraries(${tool} PRIVATE songcore)
    target_include_directories(${tool} PRIVATE "${PT_NATIVE_DIR}")
    # The sequencer headers compiled here round as songcore does.
    if(MSVC)
        target_compile_options(${tool} PRIVATE /fp:precise)
    else()
        target_compile_options(${tool} PRIVATE -fno-fast-math -ffp-contract=off)
    endif()
    if(PT_BENCH_STATIC)
        target_link_options(${tool} PRIVATE -static)
        # A static glibc binary needs the whole of libpthread, or std::thread's weak symbols stay empty.
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
            target_link_libraries(${tool} PRIVATE -Wl,--whole-archive pthread -Wl,--no-whole-archive)
        endif()
    endif()
endforeach()
