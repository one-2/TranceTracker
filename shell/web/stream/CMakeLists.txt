# The stream page (docs/STREAM.md): trance-radio's generator, this tree's engine and UI drawing.
# No SDL and no input code is linked.
#   sh shell/web/stream/fetch-radio.sh <radio>
#   emcmake cmake -C shell/web/cache.cmake -S shell/web/stream -B build-stream -DRADIO_DIR=<radio>
#   cmake --build build-stream --target stream
cmake_minimum_required(VERSION 3.22.1)
project(trancetracker-stream LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT EXISTS "${RADIO_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "set -DRADIO_DIR to the directory that fetch-radio.sh filled")
endif()
# Its targets (radiocore) and, through engine/native, this tree's (pt-ui). Only what `stream` needs builds.
add_subdirectory("${RADIO_DIR}" radio EXCLUDE_FROM_ALL)

add_executable(stream stream.cpp)
# radiocore exports no include directory of its own.
target_include_directories(stream PRIVATE "${RADIO_DIR}/src")
target_link_libraries(stream PRIVATE radiocore pt-ui)
target_compile_options(stream PRIVATE -Wall -Wextra)
if(EMSCRIPTEN)
    target_link_options(stream PRIVATE
            -sSTACK_SIZE=5MB
            -sINITIAL_MEMORY=256MB
            -sALLOW_MEMORY_GROWTH=1
            -sENVIRONMENT=web
            -sDYNAMIC_EXECUTION=0
            -sEXPORTED_RUNTIME_METHODS=UTF8ToString,HEAPU8,HEAPF32
            -sASSERTIONS=1)
endif()
