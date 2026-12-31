# The performance log's two build-time values (docs/perf-log.md), for the target that compiles app.cpp:
#   TT_PERF_URL  -DTT_PERF_URL=..., else the environment's. Empty: nothing is sent. Never in the source.
#   PT_COMMIT    the commit built: GITHUB_SHA, else git's HEAD, else "unknown".
function(pt_perf_definitions target)
    if(NOT DEFINED TT_PERF_URL)
        set(TT_PERF_URL "$ENV{TT_PERF_URL}")
    endif()
    if(NOT TT_PERF_URL MATCHES "^[]A-Za-z0-9:/._~%[-]*$")
        message(WARNING "TT_PERF_URL has characters an address does not have - left empty")
        set(TT_PERF_URL "")
    endif()
    set(commit "$ENV{GITHUB_SHA}")
    if(NOT commit)
        execute_process(COMMAND git -C "${CMAKE_CURRENT_FUNCTION_LIST_DIR}" rev-parse HEAD
                        OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    if(NOT commit)
        set(commit "unknown")
    endif()
    string(SUBSTRING "${commit}" 0 10 commit)
    target_compile_definitions(${target} PRIVATE "TT_PERF_URL=\"${TT_PERF_URL}\"" "PT_COMMIT=\"${commit}\"")
endfunction()
