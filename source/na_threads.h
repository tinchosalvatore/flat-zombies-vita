#ifndef NA_THREADS_H
#define NA_THREADS_H
#include <stdint.h>

// Thread report for hangs, see na_threads.c
void na_thread_register(const char *tag, void *start);
void na_thread_wait_begin(const char *what, const void *addr, int val);
void na_thread_wait_end(void);
void na_threads_report(void);
uintptr_t na_thread_wait_sp(int tid); // stack pointer of its futex wait, 0 if in none
int na_thread_stack(int tid, uintptr_t *lo, uintptr_t *hi);
int na_is_return_address(uint32_t v); // in libunity or libil2cpp
void na_log_cpu(int frames); // CPU time per thread since the last call
// Logs the return addresses into the game libraries found on this thread's stack
void na_log_stack(const char *what);

#endif
