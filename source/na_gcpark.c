/*
 * Garbage collection without signals.
 *
 * IL2CPP's Boehm GC stops the other threads with pthread_kill(): a signal
 * handler in each one notes its stack pointer, acknowledges on a semaphore
 * and sleeps until a second signal. The Vita has no signals. Here the
 * threads cooperate instead: around every blocking call (NA_PARKED) a thread
 * saves its registers on its stack and says where that is. pthread_kill()
 * waits until the target is in such a call, fills in for it what the handler
 * would have written, and the thread is held back when its call returns until
 * the "restart" signal. A thread is never stopped inside malloc() this way.
 *
 * The addresses are those of version 2.0.8 (build 599), read from the
 * suspend handler at 0xa02544, GC_suspend_all at 0xa026c8 and
 * GC_restart_all at 0xa02924.
 */

#include "na_gcpark.h"
#include "na_sync.h"
#include "na_modules.h"
#include "na_stats.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <errno.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>

#define GC_THREADS 0x299b3e8       // GC_thread[256], hashed by pthread_t
#define GC_STOP_COUNT 0x299b3d4
#define GC_ACK_SEM 0x299b3dc
#define GC_RETRY_SIGNALS 0x2916c70
#define SIG_SUSPEND 30
#define SIG_RESTART 24

typedef struct gc_thread {
    struct gc_thread *next;
    pthread_t id;
    volatile uint32_t last_stop_count;
    void *stack_ptr;
} gc_thread;

int sem_post_soloader(int *uid);

#define MAX_SLOTS 128
typedef struct {
    int used;
    pthread_t id;
    na_park *volatile parked;
    volatile int suspended;
} slot;

static slot slots[MAX_SLOTS];
static SceKernelLwMutexWork mtx;
static SceKernelLwCondWork cond;
static int ready = 0;
static volatile int stopping = 0; // the collector waits for some thread to park

int na_gc_enabled(void) {
    static int on = -1;
    if (on < 0) { // first call: main thread, before the libraries run
        sceKernelCreateLwMutex(&mtx, "gcpark", 0, 0, NULL);
        sceKernelCreateLwCond(&cond, "gcpark", 0, &mtx, NULL);
        on = file_exists(DATA_PATH "sin_gc.txt") ? 0 : 1;
        l_info("[GC] garbage collector %s", on ? "ON" : "off");
        ready = on;
    }
    return on;
}

static uintptr_t gc_addr(uint32_t off) {
    return (uintptr_t)na_libs[NA_LIB_IL2CPP].load_addr + off;
}

static slot *find(pthread_t id) {
    for (int i = 0; i < MAX_SLOTS; i++)
        if (slots[i].used && pthread_equal(slots[i].id, id)) return &slots[i];
    return NULL;
}

/*
 * Going in and out of a blocking call takes no lock while no collection is on: the
 * thread writes `parked` and then reads `suspended`/`stopping`; the collector writes
 * those first and then reads `parked`. With a barrier in between, one of the two
 * always sees the other.
 */
static slot *my_slot(void) {
    na_self_t *self = na_self();
    if (self->park) return self->park;
    pthread_t me = pthread_self();
    sceKernelLockLwMutex(&mtx, 1, NULL);
    slot *s = NULL;
    for (int i = 0; i < MAX_SLOTS && !s; i++)
        if (!slots[i].used) {
            s = &slots[i];
            memset(s, 0, sizeof(*s));
            s->id = me;
            s->used = 1;
        }
    sceKernelUnlockLwMutex(&mtx, 1);
    if (!s) l_error("[GC] more than %d threads", MAX_SLOTS);
    self->park = s;
    return s;
}

void na_park_enter(na_park *pk) {
    if (!ready) return;
    slot *s = my_slot();
    pk->nested = !s || s->parked;
    pk->since = 0;
    if (pk->nested) return;
#ifndef NA_RELEASE
    if (sceKernelGetThreadId() == na_main_thread) pk->since = sceKernelGetProcessTimeWide();
#endif
    __sync_synchronize(); // the registers in pk before the pointer to it
    s->parked = pk;
    __sync_synchronize();
    if (stopping) {
        sceKernelLockLwMutex(&mtx, 1, NULL);
        sceKernelSignalLwCondAll(&cond);
        sceKernelUnlockLwMutex(&mtx, 1);
    }
}

void na_park_exit(na_park *pk) {
    if (!ready || pk->nested) return;
    if (pk->since) na_stats.wait_us += (uint32_t)(sceKernelGetProcessTimeWide() - pk->since);
    slot *s = na_self()->park;
    if (!s) return;
    __sync_synchronize();
    s->parked = NULL;
    __sync_synchronize();
    if (!s->suspended) return;
    int err = errno; // the caller looks at the blocking call's errno
    sceKernelLockLwMutex(&mtx, 1, NULL);
    if (s->suspended) { // a collection is on, or starting: stay parked
        s->parked = pk;
        sceKernelSignalLwCondAll(&cond);
        while (s->suspended) sceKernelWaitLwCond(&cond, NULL);
        s->parked = NULL;
    }
    sceKernelUnlockLwMutex(&mtx, 1);
    errno = err;
}

void na_park_poll(void) {
    NA_PARK_BEGIN(pk);
    na_park_exit(&pk);
}

void na_park_thread_done(void) {
    na_self_t *self = na_self();
    slot *s = self->park;
    if (!ready || !s) return;
    sceKernelLockLwMutex(&mtx, 1, NULL);
    self->park = NULL;
    s->used = 0;
    sceKernelUnlockLwMutex(&mtx, 1);
}

int na_gc_signal(pthread_t t, int sig) {
    gc_thread **table = (gc_thread **)gc_addr(GC_THREADS);
    uint32_t count = *(volatile uint32_t *)gc_addr(GC_STOP_COUNT);
    int retry = *(volatile int *)gc_addr(GC_RETRY_SIGNALS);
    gc_thread *g = NULL;
    for (int i = 0; i < 256 && !g; i++)
        for (g = table[i]; g && !pthread_equal(g->id, t); g = g->next) {}
    if (!g) return 3; // ESRCH

    static uint64_t stopped_at = 0;
    if (sig == SIG_SUSPEND && !stopped_at) stopped_at = sceKernelGetProcessTimeWide();
    if (sig == SIG_RESTART && stopped_at) {
        na_stats.gc_us += (uint32_t)(sceKernelGetProcessTimeWide() - stopped_at);
        na_stats.gc_n++;
        stopped_at = 0;
    }

    int ack = 0;
    sceKernelLockLwMutex(&mtx, 1, NULL);
    slot *s = find(t);
    if (sig == SIG_SUSPEND) {
        uint64_t t0 = sceKernelGetProcessTimeWide();
        int warned = 0;
        stopping = 1;
        if (s) s->suspended = 1; // from here on it cannot leave a blocking call
        __sync_synchronize();
        // Read once: a thread that is waking up clears `parked`, sees `suspended` and puts the same one
        // back. Reading it again in between gave the collector a null stack ("sp not set!", abort).
        na_park *parked;
        while (!s || !(parked = *(na_park *volatile *)&s->parked)) {
            unsigned us = 100000;
            sceKernelWaitLwCond(&cond, &us);
            s = find(t);
            if (s) s->suspended = 1;
            __sync_synchronize();
            if (!warned && sceKernelGetProcessTimeWide() - t0 > 1000000) {
                warned = 1;
                l_warn("[GC] thread %p has been running for 1 s without a wait", (void *)t);
            }
        }
        stopping = 0;
        g->stack_ptr = parked;
        __sync_synchronize();
        g->last_stop_count = count & ~1u;
        ack = 1;
    } else if (sig == SIG_RESTART) {
        if (s) s->suspended = 0;
        sceKernelSignalLwCondAll(&cond);
        if (retry) {
            g->last_stop_count = count | 1;
            ack = 1;
        }
    }
    sceKernelUnlockLwMutex(&mtx, 1);
    if (ack) sem_post_soloader((int *)gc_addr(GC_ACK_SEM));

    static int logged = 0;
    if (logged++ < 12) l_info("[GC] signal %d to %p, stop count %u, retry %d", sig, (void *)t, (unsigned)count, retry);
    return 0;
}

void na_gc_stress(int frame) {
    static int on = -1;
    static void (*collect)(int) = NULL;
    static uint64_t total = 0, worst = 0;
    static int runs = 0;
    if (on < 0) {
        on = ready && file_exists(DATA_PATH "gc_estres.txt");
        if (on) collect = (void (*)(int))na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gc_collect");
    }
    if (!on || !collect || frame < 10 || frame % 5) return;
    uint64_t t = sceKernelGetProcessTimeWide();
    collect(2);
    t = sceKernelGetProcessTimeWide() - t;
    total += t;
    if (t > worst) worst = t;
    if (++runs % 50 == 0)
        l_info("[GC] %d forced collections, average %u us, worst %u us", runs, (unsigned)(total / runs), (unsigned)worst);
}

/*
 * A collection stops the game some 100 ms on the console, and it comes when enough garbage has piled up: often in the middle of a fight.
 * With no zombie alive (na_lookup.c tells) and more than CALM_KB piled up since the last one, it is done then. sin_gc_calma.txt: never.
 */
#define CALM_KB 1024
#define CALM_US 15000000ull
static volatile int calm = 0;
static uint32_t calm_runs = 0, calm_worst = 0;

void na_gc_calm(void) { if (!calm) calm = 1; }
void na_gc_level(void) { calm = 2; } // a level begins: loading left several MB

// Between two frames
void na_gc_frame(void) {
    static int on = -1;
    static void (*collect)(int) = NULL;
    static int64_t (*used)(void) = NULL;
    static uint32_t least = 0, enough = CALM_KB;
    static uint64_t last = 0, apart = CALM_US;
    if (!calm) return;
    int begins = calm == 2;
    calm = 0;
    if (on < 0) {
        collect = (void (*)(int))na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gc_collect");
        used = (int64_t (*)(void))na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gc_get_used_size");
        on = ready && collect && used && !file_exists(DATA_PATH "sin_gc_calma.txt");
        if (file_exists(DATA_PATH "gc_calma_ya.txt")) enough = 16, apart = 2000000; // test
        l_info("[GC] collecting while no zombie is near: %s", on ? "yes" : "no");
    }
    if (!on) return;
    uint32_t now = (uint32_t)(used() >> 10);
    if (!least || now < least) least = now; // the game's own collections show here
    if (!begins && now - least < enough) return;
    uint64_t t = sceKernelGetProcessTimeWide();
    if (!begins && last && t - last < apart) return;
    collect(2);
    last = sceKernelGetProcessTimeWide();
    least = (uint32_t)(used() >> 10);
    calm_runs++;
    if (last - t > calm_worst) calm_worst = (uint32_t)(last - t);
    l_info("[GC] calm collection %u: %u KB to %u KB in %u us (worst %u)", (unsigned)calm_runs, (unsigned)now, (unsigned)least,
           (unsigned)(last - t), (unsigned)calm_worst);
}
