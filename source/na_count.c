/*
 * How often the game calls the functions the port gives it (locks, memory, ...),
 * per frame and per thread. With contar.txt only. The counts do not depend on the
 * speed of the machine, so Vita3K is good enough to get them.
 */
#include "na_count.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <string.h>

#ifndef NA_RELEASE
#define MAX 256
__attribute__((used)) void *na_count_real[MAX];
__attribute__((used)) uint32_t na_count_n[MAX * 4]; // by thread: others, main, render
__attribute__((used)) uint32_t na_count_tp[2];      // thread pointers of main and render
static const char *names[MAX];
static int used = 0;

extern uint32_t na_count_thunks[];
__asm__(".text\n.arm\n.align 3\n"
        "na_count_thunks:\n"
        ".set k, 0\n.rept 256\n movw r12, #k\n b 1f\n.set k, k+1\n.endr\n"
        "1: push {r0-r3}\n lsl r3, r12, #2\n mrc p15, 0, r0, c13, c0, 3\n"
        " ldr r1, =na_count_tp\n ldm r1, {r1, r2}\n"
        " cmp r0, r1\n addeq r3, r3, #1\n cmp r0, r2\n addeq r3, r3, #2\n"
        " ldr r1, =na_count_n\n ldr r2, [r1, r3, lsl #2]\n add r2, r2, #1\n str r2, [r1, r3, lsl #2]\n"
        " ldr r1, =na_count_real\n ldr r12, [r1, r12, lsl #2]\n pop {r0-r3}\n bx r12\n.ltorg\n");

void na_count_this_thread(int which) {
    if (na_count_tp[which]) return;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(na_count_tp[which]));
}

uintptr_t na_count_wrap(const char *name, uintptr_t func) {
    static const char *const prefixes[] = { "pthread_", "sem_", "syscall", "sched_", "clock", "gettimeofday", "nanosleep",
        "usleep", "mem", "malloc", "free", "calloc", "realloc", "posix_memalign", "__aeabi_mem", "str", "sin", "cos",
        "pow", "sqrt", "floor", "ceil", "fmod", "atan", "round", "exp", "log", "qsort", "snprintf", "vsnprintf" };
    static int on = -1;
    if (on < 0) on = file_exists(DATA_PATH "contar.txt");
    if (!on) return func;
    for (unsigned i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        if (strncmp(name, prefixes[i], strlen(prefixes[i])) != 0 || used == MAX) continue;
        na_count_real[used] = (void *)func;
        names[used] = name;
        return (uintptr_t)na_count_thunks + 8 * used++;
    }
    return func;
}

void na_count_report(int frames) {
    if (!used) return;
    static uint32_t last[MAX * 4];
    for (int i = 0; i < used; i++) {
        uint32_t d[3];
        for (int k = 0; k < 3; k++) {
            d[k] = (na_count_n[i * 4 + k] - last[i * 4 + k]) / frames;
            last[i * 4 + k] = na_count_n[i * 4 + k];
        }
        if (d[0] + d[1] + d[2] >= 5)
            l_info("[COUNT] main %6u, render %6u, others %6u per frame: %s", d[1], d[2], d[0], names[i]);
    }
}
#else
void na_count_this_thread(int which) {}
uintptr_t na_count_wrap(const char *name, uintptr_t func) { return func; }
void na_count_report(int frames) {}
#endif
