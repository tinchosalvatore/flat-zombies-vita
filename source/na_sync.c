/*
 * Per-thread variables and futexes.
 *
 * pthread_getspecific: the SDK's keeps the values of a thread in a linked list and
 * walks it on every read. Unity makes over a hundred keys and reads them some 30
 * times per object drawn. Here it is an array indexed by the key, as on
 * Android; the array hangs from a slot of the thread's own area.
 *
 * Futexes (Unity's locks, semaphores and job queues): each waiter queues with its
 * address and sleeps on its own semaphore, so a wake reaches the threads it is for,
 * and one that nobody waits for makes no kernel call.
 */
#include "na_sync.h"
#include "na_gcpark.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <errno.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdlib.h>
#include <string.h>

static int tls_key = 0;          // of sceKernelGetTLSAddr
static intptr_t tls_delta = 0;   // from the thread pointer to that slot
static int tls_direct = 0;
static SceKernelLwMutexWork lock;
static na_self_t *all = NULL;
static pthread_key_t exit_key;   // its destructor cleans up when a thread ends
static struct { int used; void (*destructor)(void *); } keys[NA_KEYS];
static int n_keys = 0;

static inline uintptr_t thread_pointer(void) {
    uintptr_t tp;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
    return tp;
}

static inline na_self_t **self_slot(void) {
    if (__builtin_expect(tls_direct, 1)) return (na_self_t **)(thread_pointer() + tls_delta);
    return (na_self_t **)sceKernelGetTLSAddr(tls_key);
}

static void thread_ends(void *p) {
    na_self_t *s = p;
    // As in POSIX: a destructor may set other values, so a few rounds
    for (int round = 0, again = 1; round < 4 && again; round++) {
        again = 0;
        for (int i = 1; i < NA_KEYS; i++) {
            void *v = s->values[i];
            s->values[i] = NULL;
            if (!v || !keys[i].used || !keys[i].destructor) continue;
            keys[i].destructor(v);
            again = 1;
        }
    }
    na_park_thread_done();
    sceKernelLockLwMutex(&lock, 1, NULL);
    for (na_self_t **q = &all; *q; q = &(*q)->next)
        if (*q == s) {
            *q = s->next;
            break;
        }
    sceKernelUnlockLwMutex(&lock, 1);
    *self_slot() = NULL;
    sceKernelDeleteSema(s->sema);
    free(s);
}

static __attribute__((noinline)) na_self_t *self_create(void) {
    na_self_t *s = calloc(1, sizeof(*s));
    if (!s) {
        l_fatal("[SYNC] no memory for a thread's variables");
        abort();
    }
    if (tls_direct && (uintptr_t)sceKernelGetTLSAddr(tls_key) != thread_pointer() + tls_delta) {
        l_error("[SYNC] this thread's area is laid out differently");
        tls_direct = 0;
    }
    s->sema = sceKernelCreateSema("na_futex", 0, 0, 0x7fffffff, NULL);
    if (s->sema < 0) l_error("[SYNC] semaphore: 0x%x", s->sema);
    *self_slot() = s;
    sceKernelLockLwMutex(&lock, 1, NULL);
    s->next = all;
    all = s;
    sceKernelUnlockLwMutex(&lock, 1);
    pthread_setspecific(exit_key, s);
    return s;
}

na_self_t *na_self(void) {
    na_self_t *s = *self_slot();
    return __builtin_expect(s != NULL, 1) ? s : self_create();
}

int na_key_create(uint32_t *key, void (*destructor)(void *)) {
    int r = EAGAIN;
    sceKernelLockLwMutex(&lock, 1, NULL);
    for (uint32_t i = 1; i < NA_KEYS && r; i++) { // 0 is never a key
        if (keys[i].used) continue;
        keys[i].destructor = destructor;
        keys[i].used = 1;
        n_keys++;
        *key = i;
        r = 0;
    }
    sceKernelUnlockLwMutex(&lock, 1);
    if (r) l_error("[SYNC] more than %d thread variables", NA_KEYS);
    return r;
}

int na_key_delete(uint32_t key) {
    if (key >= NA_KEYS || !keys[key].used) return EINVAL;
    sceKernelLockLwMutex(&lock, 1, NULL);
    for (na_self_t *s = all; s; s = s->next) s->values[key] = NULL;
    keys[key].destructor = NULL;
    keys[key].used = 0;
    n_keys--;
    sceKernelUnlockLwMutex(&lock, 1);
    return 0;
}

void *na_getspecific(uint32_t key) {
    na_self_t *s = *self_slot();
    return s && key < NA_KEYS ? s->values[key] : NULL;
}

int na_setspecific(uint32_t key, const void *value) {
    if (key >= NA_KEYS || !keys[key].used) return EINVAL;
    na_self()->values[key] = (void *)value;
    return 0;
}

/*
 * Futexes
 */
#define BUCKETS 64
typedef struct waiter {
    struct waiter *next;
    volatile int *addr;
    int sema;
    int woken; // out of the queue, its semaphore is or will be signalled
} waiter;
static struct {
    SceKernelLwMutexWork lock;
    waiter *head;
    volatile int n; // waiting or about to
} buckets[BUCKETS];

static inline int bucket_of(volatile int *addr) {
    return (((uintptr_t)addr >> 2) * 2654435761u) >> 26;
}

static void unlink_waiter(int b, waiter *w) {
    for (waiter **q = &buckets[b].head; *q; q = &(*q)->next)
        if (*q == w) {
            *q = w->next;
            return;
        }
}

int na_futex_wait(volatile int *addr, int val, uint64_t timeout_us) {
    uint64_t deadline = timeout_us ? sceKernelGetProcessTimeWide() + timeout_us : 0;
    int b = bucket_of(addr), r = 0;
    waiter w = { NULL, addr, na_self()->sema, 0 };
    // Counted before looking at the value: a waker changes the value first and
    // looks at the count after, so one of the two always sees the other
    __sync_fetch_and_add(&buckets[b].n, 1);
    sceKernelLockLwMutex(&buckets[b].lock, 1, NULL);
    if (*addr != val) {
        r = EAGAIN;
    } else {
        waiter **q = &buckets[b].head;
        while (*q) q = &(*q)->next;
        *q = &w; // last: first come, first served
    }
    sceKernelUnlockLwMutex(&buckets[b].lock, 1);
    while (!r) {
        uint64_t left = 500000; // now and then the value is looked at again, just in case
        if (deadline) {
            uint64_t now = sceKernelGetProcessTimeWide();
            uint64_t rest = deadline > now ? deadline - now : 1;
            if (rest < left) left = rest;
        }
        SceUInt timeout = (SceUInt)left;
        if (sceKernelWaitSema(w.sema, 1, &timeout) >= 0) break;
        sceKernelLockLwMutex(&buckets[b].lock, 1, NULL);
        int woken = w.woken, changed = *addr != val;
        int late = deadline && sceKernelGetProcessTimeWide() >= deadline;
        if (!woken && (late || changed)) unlink_waiter(b, &w);
        sceKernelUnlockLwMutex(&buckets[b].lock, 1);
        if (woken) { // just as it timed out: take the signal, or the next wait would find it
            sceKernelWaitSema(w.sema, 1, NULL);
            break;
        }
        if (late) r = ETIMEDOUT;
        else if (changed) break;
    }
    __sync_fetch_and_sub(&buckets[b].n, 1);
    return r;
}

int na_futex_wake(volatile int *addr, int count) {
    int b = bucket_of(addr), total = 0;
    __sync_synchronize();
    if (!buckets[b].n) return 0;
    while (total < count) {
        int semas[16], n = 0;
        sceKernelLockLwMutex(&buckets[b].lock, 1, NULL);
        for (waiter **q = &buckets[b].head; *q && n < 16 && total + n < count;) {
            waiter *w = *q;
            if (w->addr != addr) {
                q = &w->next;
                continue;
            }
            *q = w->next;
            w->woken = 1;
            semas[n++] = w->sema;
        }
        sceKernelUnlockLwMutex(&buckets[b].lock, 1);
        for (int i = 0; i < n; i++) sceKernelSignalSema(semas[i], 1);
        total += n;
        if (n < 16) break;
    }
    return total;
}

void na_sync_init(void) {
    sceKernelCreateLwMutex(&lock, "na_self", 0, 0, NULL);
    for (int i = 0; i < BUCKETS; i++) sceKernelCreateLwMutex(&buckets[i].lock, "na_futex", 0, 0, NULL);
    // Slots 0x88 and 0x89 are the SDK's
    for (tls_key = 0xA0; tls_key < 0xF0 && *(void **)sceKernelGetTLSAddr(tls_key); tls_key++) {}
    tls_delta = (intptr_t)((uintptr_t)sceKernelGetTLSAddr(tls_key) - thread_pointer());
    tls_direct = 1;
    pthread_key_create(&exit_key, thread_ends);
    na_self();
    l_info("[SYNC] thread variables in slot 0x%x, %d bytes from the thread pointer", tls_key, (int)tls_delta);
}

#ifndef NA_RELEASE
// The SDK's functions with as many keys as the game has, against these
static void *bench_thread(void *arg) {
    enum { N = 2000 };
    static pthread_key_t sdk[NA_KEYS];
    int n = n_keys;
    for (int i = 0; i < n; i++) {
        pthread_key_create(&sdk[i], NULL);
        pthread_setspecific(sdk[i], &sdk[i]);
    }
    uint32_t key = 0;
    volatile uintptr_t sum = 0;
    na_key_create(&key, NULL);
    na_setspecific(key, &key);
    uint64_t t[6];
    t[0] = sceKernelGetProcessTimeWide();
    for (int i = 0; i < N; i++) sum += (uintptr_t)pthread_getspecific(sdk[(i * 7) % n]);
    t[1] = sceKernelGetProcessTimeWide();
    for (int i = 0; i < N; i++) sum += (uintptr_t)na_getspecific(key);
    t[2] = sceKernelGetProcessTimeWide();
    static volatile int word = 0;
    for (int i = 0; i < N; i++) na_futex_wake(&word, 1);
    t[3] = sceKernelGetProcessTimeWide();
    for (int i = 0; i < N; i++) na_park_poll();
    t[4] = sceKernelGetProcessTimeWide();
    for (int i = 0; i < N / 10; i++) NA_PARKED(na_futex_wait(&word, 0, 1));
    t[5] = sceKernelGetProcessTimeWide();
#define NS(k, n) (unsigned)((t[k + 1] - t[k]) * 1000 / (n))
    l_info("[SYNC] %d keys; ns each: SDK getspecific %u, ours %u, wake of nobody %u, park %u, 1 us futex wait %u",
           n, NS(0, N), NS(1, N), NS(2, N), NS(3, N), NS(4, N / 10));
    na_key_delete(key);
    for (int i = 0; i < n; i++) pthread_key_delete(sdk[i]);
    return NULL;
}

void na_sync_bench(void) {
    pthread_t th;
    if (n_keys && pthread_create(&th, NULL, bench_thread, NULL) == 0) pthread_detach(th);
}
#else
void na_sync_bench(void) {}
#endif
