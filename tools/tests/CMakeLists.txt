# Headless engine tests. Built by .github/workflows/engine-tests.yml against this tree's native/ and,
# for the render comparison, a second time against another one (-DPT_NATIVE_DIR=…/native).
cmake_minimum_required(VERSION 3.22.1)
project(pt_engine_tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PT_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../native" CACHE PATH "the native/ tree under test")
add_subdirectory("${PT_NATIVE_DIR}" native)
find_package(Threads REQUIRED)

# ⚠️ IEEE-exact, as songcore: these compile songcore's headers.
function(pt_test_exe name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE songcore Threads::Threads)
    target_compile_options(${name} PRIVATE -fno-fast-math -ffp-contract=off -Wall -Wextra)
endfunction()

pt_test_exe(render_ptp)          # uses only what upstream has, so it builds against either tree
if(EXISTS "${PT_NATIVE_DIR}/songcore/bus_graph.h")
    pt_test_exe(bus_tests)
    pt_test_exe(alloc_test)
endif()
if(EXISTS "${PT_NATIVE_DIR}/synths/va/va-voice.h")
    pt_test_exe(va_tracker_test)
    pt_test_exe(demo_test)           # the browser preview's song
    pt_test_exe(va_tests)
    # The factory sounds in the user's folders: the shell's installer and the UI's file browser.
    if(EXISTS "${PT_NATIVE_DIR}/synths/drums/drum-kit.h")
        pt_test_exe(drums_test)          # BOOM, the drum machine
    endif()
    pt_test_exe(sounds_test)
    target_link_libraries(sounds_test PRIVATE pt-ui)
    target_include_directories(sounds_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../shell)
    file(GLOB_RECURSE VA_TEST_SOURCES CONFIGURE_DEPENDS ${PT_NATIVE_DIR}/synths/va/*.cpp ${PT_NATIVE_DIR}/synths/va/*.cc)
    target_sources(va_tests PRIVATE ${VA_TEST_SOURCES})
endif()
# The help screens' control lines, pressed on the button mapper.
if(TARGET pt-ui AND EXISTS "${PT_NATIVE_DIR}/synths/va/va-voice.h")
    pt_test_exe(keys_test)
    target_link_libraries(keys_test PRIVATE pt-ui)
endif()
