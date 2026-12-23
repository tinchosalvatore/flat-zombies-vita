#ifndef NA_SYNC_H
#define NA_SYNC_H

#include <pthread.h>
#include <stdint.h>
#include <time.h>

/*
 * Per-thread data and futexes for the game, see na_sync.c.
 */
#define NA_KEYS 1024
typedef struct na_self_t {
    void *values[NA_KEYS];    // pthread_getspecific, by key
    struct na_self_t *next;   // all of them
    int sema;                 // this thread's futex waits
    void *park;               // na_gcpark.c: its slot
    void *slot;               // na_threads.c: its slot
} na_self_t;

na_self_t *na_self(void); // the calling thread's, created on first use

int na_key_create(uint32_t *key, void (*destructor)(void *));
int na_key_delete(uint32_t key);
void *na_getspecific(uint32_t key);
int na_setspecific(uint32_t key, const void *value);

// 0 or an errno (newlib's)
int na_futex_wait(volatile int *addr, int val, uint64_t timeout_us); // 0 = no timeout
int na_futex_wake(volatile int *addr, int count); // how many threads it woke

void na_sync_init(void);  // main thread, before the libraries are loaded
void na_sync_bench(void); // [SYNC] log lines: what each operation costs on this machine

#endif
