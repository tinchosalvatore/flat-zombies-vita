#ifndef NA_THREADS_H
#define NA_THREADS_H

// Thread report for hangs, see na_threads.c
void na_thread_register(const char *tag, void *start);
void na_thread_wait_begin(const char *what, const void *addr, int val);
void na_thread_wait_end(void);
void na_threads_report(void);
void na_log_cpu(int frames); // CPU time per thread since the last call
// Logs the return addresses into the game libraries found on this thread's stack
void na_log_stack(const char *what);

#endif
