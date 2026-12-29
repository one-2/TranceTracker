# pt-maxload (maxload.cpp): the maximum-load check of .github/workflows/ci.yml.
cmake_minimum_required(VERSION 3.22.1)
project(pt-maxload LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(../../../native native EXCLUDE_FROM_ALL)
find_package(Threads REQUIRED)

add_executable(pt-maxload maxload.cpp)
target_link_libraries(pt-maxload PRIVATE songcore Threads::Threads)
# gcc 8 (the Miyoo toolchain) keeps std::filesystem in stdc++fs, as native/CMakeLists.txt says.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
    target_link_libraries(pt-maxload PRIVATE stdc++fs)
endif()
# It compiles songcore's headers, so it rounds as songcore does.
target_compile_options(pt-maxload PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra)

option(PT_MAXLOAD_STATIC "Link pt-maxload statically" OFF)
if(PT_MAXLOAD_STATIC)
    target_link_options(pt-maxload PRIVATE -static)
    # A static glibc binary needs the whole of libpthread, or std::thread's weak symbols stay empty.
    target_link_libraries(pt-maxload PRIVATE -Wl,--whole-archive pthread -Wl,--no-whole-archive)
endif()
