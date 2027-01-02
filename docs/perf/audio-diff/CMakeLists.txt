# The test renderer over a copy of native/ (engine.sh). Never part of the product build.
cmake_minimum_required(VERSION 3.22.1)
project(ad_render C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
add_subdirectory("${PT_NATIVE_DIR}" native EXCLUDE_FROM_ALL)
find_package(Threads REQUIRED)
add_executable(ad_render render.cpp)
target_include_directories(ad_render PRIVATE "${PT_NATIVE_DIR}" "${PT_NATIVE_DIR}/../tools/tests")
target_link_libraries(ad_render PRIVATE songcore Threads::Threads)
target_compile_options(ad_render PRIVATE -fno-fast-math -ffp-contract=off)

# pt-bench's loads with the float output kept (engine.sh copies and taps bench.cpp).
set(PT_BENCH_DIR "${PT_NATIVE_DIR}/../tools/bench")
add_executable(ad_bench ${PT_BENCH_DIR}/bench.cpp ${PT_BENCH_DIR}/android-log.cpp)
target_include_directories(ad_bench PRIVATE "${PT_NATIVE_DIR}")
target_link_libraries(ad_bench PRIVATE songcore Threads::Threads)
target_compile_options(ad_bench PRIVATE -fno-fast-math -ffp-contract=off)
