// Two libc calls replaced for the browser build. A definition here wins over libc's.
//
// Threads: there are none (no SharedArrayBuffer over plain HTTP). Emscripten's stub pthread_create
// fails, so std::thread would throw. Here the thread body runs at once, on the caller, and join has
// nothing to wait for.
// ⚠️ Correct only for a thread that ends by itself. The engine's SoundFont load is one; its next
// poll collects the result. A thread that loops until told to stop would hang the page.
//
// fsync: under ASYNCIFY Emscripten's suspends the program until IndexedDB answers. A save also runs
// from ptweb_hide(), a call from the page that must not suspend. pre.js's autoPersist stores the
// files.

#include <pthread.h>
#include <unistd.h>

extern "C" {

int pthread_create(pthread_t* thread, const pthread_attr_t*, void* (*start)(void*), void* arg) {
    static unsigned long next = 1;   // never 0: std::thread reads 0 as "no thread"
    *thread = (pthread_t)(next++);
    start(arg);
    return 0;
}

int pthread_join(pthread_t, void** result) {
    if (result) *result = nullptr;
    return 0;
}

int pthread_detach(pthread_t) { return 0; }

int fsync(int) { return 0; }

}  // extern "C"
