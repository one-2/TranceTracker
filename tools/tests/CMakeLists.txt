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
pt_test_exe(project_io_test)     # what a save writes, and the project id of a trace
pt_test_exe(media_test)          # the system's media control and the transport (shell/)
if(EXISTS "${PT_NATIVE_DIR}/songcore/bus_graph.h")
    pt_test_exe(bus_tests)
    pt_test_exe(alloc_test)
    pt_test_exe(repeat_test)         # two exports of one song are the same bytes
endif()
if(EXISTS "${PT_NATIVE_DIR}/songcore/midi_feel.h")
    pt_test_exe(feel_test)
    pt_test_exe(feel_ui_test)    # the patch screen, driven and drawn without a window
    target_link_libraries(feel_ui_test PRIVATE pt-ui)
endif()
if(EXISTS "${PT_NATIVE_DIR}/synths/va/va-voice.h")
    pt_test_exe(va_tracker_test)
    pt_test_exe(demo_test)           # the browser preview's song
    pt_test_exe(va_tests)
    pt_test_exe(get_test)            # the sample browser's GET row
    target_link_libraries(get_test PRIVATE pt-ui)
    # The factory sounds in the user's folders: the shell's installer and the UI's file browser.
    if(EXISTS "${PT_NATIVE_DIR}/synths/drums/drum-kit.h")
        pt_test_exe(drums_test)          # BOOM, the drum machine
    endif()
    pt_test_exe(sounds_test)
    target_link_libraries(sounds_test PRIVATE pt-ui)
    target_include_directories(sounds_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../shell)
    # The demo song in the user's folders: the shell's installer and PROJECT's LOAD.
    pt_test_exe(demo_song_test)
    target_link_libraries(demo_song_test PRIVATE pt-ui)
    target_include_directories(demo_song_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../shell)
    file(GLOB_RECURSE VA_TEST_SOURCES CONFIGURE_DEPENDS ${PT_NATIVE_DIR}/synths/va/*.cpp ${PT_NATIVE_DIR}/synths/va/*.cc)
    target_sources(va_tests PRIVATE ${VA_TEST_SOURCES})
endif()
if(EXISTS "${PT_NATIVE_DIR}/effects/modules/desk-drive.h")
    pt_test_exe(drive_test)          # DESK DRIVE against the curve it is ported from
    pt_test_exe(desk_test)           # and as the mixer wires it
    target_include_directories(desk_test PRIVATE "${PT_NATIVE_DIR}")
    pt_test_exe(rest_test)           # DRIV skips silent blocks, and keeps its tail
    target_include_directories(rest_test PRIVATE "${PT_NATIVE_DIR}")
endif()
if(EXISTS "${PT_NATIVE_DIR}/synths/drums/drum-kit.h")
    pt_test_exe(send_test)           # what mute and PRE / POST let into the send buses
endif()
if(EXISTS "${PT_NATIVE_DIR}/synths/unit-condition.h")
    pt_test_exe(condition_test)      # the condition of the user's own synths
    target_link_libraries(condition_test PRIVATE pt-ui)
endif()
if(EXISTS "${PT_NATIVE_DIR}/songcore/arp.h")
    pt_test_exe(arp_test)            # the arpeggio generator, and its screen
    target_link_libraries(arp_test PRIVATE pt-ui)
endif()
if(EXISTS "${PT_NATIVE_DIR}/tabletop/rig.h")
    pt_test_exe(tabletop_test)       # TABLETOP: its buttons, and that it writes only what it shows
    target_include_directories(tabletop_test PRIVATE "${PT_NATIVE_DIR}")
    target_link_libraries(tabletop_test PRIVATE pt-ui)
    if(EXISTS "${PT_NATIVE_DIR}/tabletop/manual.h")
        pt_test_exe(manual_test)     # TABLETOP's starter table and manual
        target_include_directories(manual_test PRIVATE "${PT_NATIVE_DIR}")
        target_link_libraries(manual_test PRIVATE pt-ui)
    endif()
    pt_test_exe(onestep_test)        # TABLETOP: every voice of a full table on one step
    target_include_directories(onestep_test PRIVATE "${PT_NATIVE_DIR}")
    target_link_libraries(onestep_test PRIVATE pt-ui)
    pt_test_exe(tabletop_app_test)   # the TABLETOP app: no press reaches a tracker screen
    target_include_directories(tabletop_app_test PRIVATE "${PT_NATIVE_DIR}")
    target_link_libraries(tabletop_app_test PRIVATE pt-ui)
    pt_test_exe(slider_test)         # the two faders on the case
    target_include_directories(slider_test PRIVATE "${PT_NATIVE_DIR}")
    target_link_libraries(slider_test PRIVATE pt-ui)
endif()
if(EXISTS "${PT_NATIVE_DIR}/ui/perf_log.h" AND UNIX)
    pt_test_exe(perf_test)           # the performance log, LOAD VIEW and the desktop's sender
    target_sources(perf_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../shell/perf-http.cpp")
    target_include_directories(perf_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../shell" "${PT_NATIVE_DIR}")
    target_link_libraries(perf_test PRIVATE pt-ui)
endif()
# The help screens' control lines, pressed on the button mapper.
if(TARGET pt-ui AND EXISTS "${PT_NATIVE_DIR}/synths/va/va-voice.h")
    pt_test_exe(keys_test)
    target_link_libraries(keys_test PRIVATE pt-ui)
    if(EXISTS "${PT_NATIVE_DIR}/songcore/tape.h")
        pt_test_exe(tape_test)       # TAPE, the MP3 size rule, the popup after a take or a render
        target_link_libraries(tape_test PRIVATE pt-ui pt-mp3)
    endif()
    pt_test_exe(octa_test)           # TOP PANEL OCTA's scopes
    target_link_libraries(octa_test PRIVATE pt-ui)
    pt_test_exe(chord_tests)         # CHD and CH5
    target_link_libraries(chord_tests PRIVATE pt-ui)
    if(EXISTS "${PT_NATIVE_DIR}/songcore/param_lock.h")
        pt_test_exe(param_test)      # parameter changes on a step: record, undo, save, play
        target_include_directories(param_test PRIVATE "${PT_NATIVE_DIR}")
        target_link_libraries(param_test PRIVATE pt-ui)
    endif()
    # CRATE's kit is one of the shipped samples.
    target_compile_definitions(keys_test PRIVATE "PT_SOUNDS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../sounds\"")
endif()
if(EXISTS "${PT_NATIVE_DIR}/ui/modules/synth_art.h")
    # The PHOSPHOR theme, the OLED button skin and INSTRUMENT's synth drawing: the UI and the skin's PNGs.
    set(PT_SHELL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../shell")
    pt_test_exe(look_tests)
    target_sources(look_tests PRIVATE "${PT_SHELL_DIR}/skin/image.cpp")
    # device_skin.h includes SDL.h for one enum: the headers only, nothing of SDL is linked.
    target_include_directories(look_tests PRIVATE "${PT_SHELL_DIR}" "${PT_NATIVE_DIR}"
                                                  "${PT_NATIVE_DIR}/vendor/SDL2/include")
    target_link_libraries(look_tests PRIVATE pt-ui)
    target_compile_definitions(look_tests PRIVATE "PT_REPO_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../..\"")
endif()
if(EXISTS "${PT_NATIVE_DIR}/ui/modules/rack.h")
    pt_test_exe(rack_tests)          # the synth panels INSTRUMENT's drawing opens
    target_include_directories(rack_tests PRIVATE "${PT_NATIVE_DIR}")
    target_link_libraries(rack_tests PRIVATE pt-ui)
endif()
# The screen keeps one size, and only the simulated buttons take a touch: the shell's real layout, video,
# input and touch code on the SDL2 in this tree, with SDL's dummy video driver (no window, no display).
get_filename_component(PT_HERE_NATIVE "${CMAKE_CURRENT_SOURCE_DIR}/../../native" REALPATH)
get_filename_component(PT_TESTED_NATIVE "${PT_NATIVE_DIR}" REALPATH)
if(TARGET pt-ui AND PT_TESTED_NATIVE STREQUAL PT_HERE_NATIVE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON  CACHE BOOL "" FORCE)
    set(SDL_TEST   OFF CACHE BOOL "" FORCE)
    set(SDL_WAYLAND OFF CACHE BOOL "" FORCE)   # as shell/CMakeLists.txt
    set(SDL_PIPEWIRE OFF CACHE BOOL "" FORCE)
    # The dummy driver is all the test uses: no X11 or sound headers to need.
    set(SDL_UNIX_CONSOLE_BUILD ON CACHE BOOL "" FORCE)
    foreach(off X11 KMSDRM ALSA PULSEAUDIO JACK SNDIO HIDAPI)
        set(SDL_${off} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    add_subdirectory("${PT_NATIVE_DIR}/vendor/SDL2" sdl2 EXCLUDE_FROM_ALL)
    unset(CMAKE_POLICY_VERSION_MINIMUM)

    set(PT_SHELL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../shell")
    pt_test_exe(screen_test)
    target_sources(screen_test PRIVATE
            "${PT_SHELL_DIR}/sdl/sdl-input.cpp" "${PT_SHELL_DIR}/sdl/sdl-touch.cpp"
            "${PT_SHELL_DIR}/sdl/sdl-video.cpp" "${PT_SHELL_DIR}/skin/portrait2.cpp"
            "${PT_SHELL_DIR}/skin/skin.cpp" "${PT_SHELL_DIR}/skin/assets.cpp" "${PT_SHELL_DIR}/skin/image.cpp"
            "${PT_SHELL_DIR}/skin/font.cpp" "${PT_SHELL_DIR}/skin/font_raster.cpp")
    target_include_directories(screen_test PRIVATE "${PT_SHELL_DIR}" "${PT_NATIVE_DIR}")
    target_link_libraries(screen_test PRIVATE pt-ui SDL2::SDL2-static)
    target_compile_definitions(screen_test PRIVATE "PT_REPO_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../..\"")

    # SETTINGS > BUFFER: the SDL audio backend on SDL's dummy driver, no sound device.
    pt_test_exe(buffer_test)
    target_sources(buffer_test PRIVATE "${PT_SHELL_DIR}/sdl/sdl-audio-engine.cpp")
    if(UNIX AND NOT APPLE)
        target_sources(buffer_test PRIVATE "${PT_SHELL_DIR}/linux/alsa-route.cpp")
    endif()
    target_include_directories(buffer_test PRIVATE "${PT_SHELL_DIR}" "${PT_NATIVE_DIR}")
    target_link_libraries(buffer_test PRIVATE pt-ui SDL2::SDL2-static)
endif()

if(EXISTS "${PT_NATIVE_DIR}/ui/input_dispatcher.h")
    pt_test_exe(transport_test)      # START plays the song on from where it stopped
    target_link_libraries(transport_test PRIVATE pt-ui)
endif()

pt_test_exe(cut_test)            # no new note cuts a sounding one without its fade
