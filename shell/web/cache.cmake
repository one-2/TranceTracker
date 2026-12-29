# Initial cache of the browser build (`emcmake cmake -C shell/web/cache.cmake ...`).
set(CMAKE_BUILD_TYPE Release CACHE STRING "")
# The vendored SDL2, not Emscripten's port: the port is a download.
set(CMAKE_DISABLE_FIND_PACKAGE_SDL2 ON CACHE BOOL "")
# The toolchain reports an x86 CPU; libopus would then build SSE code.
set(OPUS_DISABLE_INTRINSICS ON CACHE BOOL "")
set(OPUS_STACK_PROTECTOR OFF CACHE BOOL "")
set(OPUS_FORTIFY_SOURCE OFF CACHE BOOL "")
# Emscripten does not catch C++ exceptions unless asked; the app catches parse errors and bad_alloc.
set(CMAKE_CXX_FLAGS "-fexceptions" CACHE STRING "")
set(CMAKE_EXE_LINKER_FLAGS "-fexceptions" CACHE STRING "")
