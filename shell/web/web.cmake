# The browser build of the SDL shell: the same app.cpp and pt-ui, with a web entry point.
# Included at the end of shell/CMakeLists.txt under Emscripten only. Configure with
# `emcmake cmake -C shell/web/cache.cmake -S shell -B build-web`.

get_target_property(PT_WEB_SOURCES pockettracker-sdl SOURCES)
list(REMOVE_ITEM PT_WEB_SOURCES main.cpp)
set_property(TARGET pockettracker-sdl PROPERTY SOURCES
        ${PT_WEB_SOURCES}
        web/main-web.cpp
        web/libc-web.cpp
)

set_target_properties(pockettracker-sdl PROPERTIES
        OUTPUT_NAME tracker
        SUFFIX ".js"
        LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/web/pre.js;${CMAKE_CURRENT_SOURCE_DIR}/web/demo.ptp;${CMAKE_CURRENT_SOURCE_DIR}/../sounds/SOURCES.tsv"
)

# ASYNCIFY: app.cpp's frame loop, loads and renders block; each SDL_Delay returns to the browser.
# No -pthread anywhere: the page needs no SharedArrayBuffer, so plain HTTP serves it.
target_link_options(pockettracker-sdl PRIVATE
        -sASYNCIFY
        -sASYNCIFY_STACK_SIZE=65536
        -sSTACK_SIZE=5MB
        -sINITIAL_MEMORY=256MB
        -sALLOW_MEMORY_GROWTH=1
        -sENVIRONMENT=web
        -sFORCE_FILESYSTEM=1
        # createContext: SDL's software renderer (a browser without WebGL) calls Module.createContext.
        -sEXPORTED_RUNTIME_METHODS=FS,createContext
        -sASSERTIONS=1
        -lidbfs.js
        "SHELL:--pre-js ${CMAKE_CURRENT_SOURCE_DIR}/web/pre.js"
        "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/web/demo.ptp@/demo.ptp"
        "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../sounds@/factory-sounds"
)
