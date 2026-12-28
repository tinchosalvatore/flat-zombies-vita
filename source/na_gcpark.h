#ifndef NA_GCPARK_H
#define NA_GCPARK_H

#include <pthread.h>
#include <stdint.h>

/*
 * Stopping threads for IL2CPP's garbage collector without signals, see
 * na_gcpark.c. A blocking call made by the game goes inside NA_PARKED():
 * while it lasts, the thread counts as stopped for the collector.
 */
typedef struct {
    uint32_t regs[8]; // r4-r11: may hold the only reference to an object
    int nested;
    uint64_t since;   // [PERF] log: when the main thread started waiting
} na_park;

int na_gc_enabled(void);
void na_park_enter(na_park *pk);
void na_park_exit(na_park *pk);
void na_park_poll(void);        // "stop here if a collection wants it"
void na_park_thread_done(void); // the calling thread ends
void na_gc_stress(int frame);     // test: with gc_estres.txt, a full collection every 5 frames
void na_gc_calm(void);              // no zombie is near: a good moment to collect
void na_gc_level(void);             // the first frame of a level: collects whatever loading left
void na_gc_frame(void);             // between two frames: collects if it was asked and there is enough to win
int na_gc_signal(pthread_t t, int sig); // pthread_kill for the GC's two signals

#define NA_PARK_BEGIN(pk) \
    na_park pk; \
    __asm__ volatile("stmia %0, {r4-r11}" : : "r"(pk.regs) : "memory"); \
    na_park_enter(&pk)

#define NA_PARKED(expr) ({ \
        NA_PARK_BEGIN(pk_); \
        __typeof__(expr) r_ = (expr); \
        na_park_exit(&pk_); \
        r_; })

#endif
