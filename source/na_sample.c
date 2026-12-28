/*
 * Sampling profiler. The Vita does not tell one thread where another one is, but its
 * stack can be read. Every few milliseconds of a slow frame this writes down the return
 * addresses found below a known point of the stack; tools/perfil.py rebuilds
 * the calls from them with the libraries' unwind tables. Output: muestras.bin.
 */
#include "na_sample.h"
#include "na_modules.h"
#include "na_threads.h"
#include "na_stats.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>

volatile uint32_t na_sample_frame_us = 0, na_sample_frame = 0;
volatile uintptr_t na_sample_stage = 0, na_sample_stage_sp = 0;
volatile int na_sample_render_tid = 0;

void na_sample_render_thread(void) {
    if (!na_sample_render_tid) na_sample_render_tid = sceKernelGetThreadId();
}

void na_gl_gpu_poll(void); // na_gles3.c
#define PERIOD_US 3000

// How busy the GPU is: the automatic size of the scene (na_gles3.c) goes by it
static int poller(SceSize n, void *arg) {
    while (1) {
        sceKernelDelayThread(PERIOD_US);
        na_gl_gpu_poll();
    }
    return 0;
}

#ifndef NA_RELEASE
#define SLOW_US 35000
#define WORDS 1000              // of stack looked at
#define MAX_FILE (12 * 1024 * 1024)

typedef struct {
    uint32_t magic;
    uint8_t thread, status, waiting, n; // 0 main, 1 render; SceThreadStatus; in a futex
    uint32_t frame, frame_us, stage, wait_depth; // offset in libunity; words below the anchor
} header;

static uint8_t buf[64 * 1024];
static uint32_t used = 0, written = 0;

static void sample(int which, SceUID tid, uintptr_t anchor, uintptr_t lo) {
    SceKernelThreadInfo info;
    info.size = sizeof(info);
    if (sceKernelGetThreadInfo(tid, &info) < 0) return;
    if (used + sizeof(header) + 200 * 6 > sizeof(buf)) return;
    header *h = (header *)(buf + used);
    uint8_t *o = (uint8_t *)(h + 1);
    uintptr_t wait_sp = na_thread_wait_sp(tid), unity = na_libs[NA_LIB_UNITY].load_addr;
    header head = { 0x31504D53, which, info.status, wait_sp != 0, 0, na_sample_frame, na_sample_frame_us,
                    which ? 0 : na_sample_stage - unity, wait_sp && wait_sp < anchor ? (anchor - wait_sp) / 4 : 0 };
    int last = WORDS;
    for (int d = 1; d < last && head.n < 200 && anchor - 4 * d >= lo; d++) {
        uint32_t v = *(volatile uint32_t *)(anchor - 4 * d);
        if (!na_is_return_address(v)) continue;
        // bit 31: libil2cpp, else libunity
        uint32_t rel = na_module_for_addr(v) == &na_libs[NA_LIB_UNITY] ? v - unity
                       : (v - na_libs[NA_LIB_IL2CPP].load_addr) | 0x80000000u;
        uint16_t depth = d;
        memcpy(o, &depth, 2);
        memcpy(o + 2, &rel, 4);
        o += 6;
        head.n++;
        // U+7124c8, the loop over what is drawn, keeps 34 KB of tables on the stack: on to its callees
        if (rel == 0x714388) {
            d += 9 + (0x8400 + 0x114) / 4 - 1;
            last = d + WORDS;
        }
    }
    memcpy(h, &head, sizeof(head));
    used = (o - buf + 3) & ~3u;
}

static int sampler(SceSize n, void *arg) {
    uint32_t slow = file_exists(DATA_PATH "muestras.txt") ? 0 : SLOW_US; // test: every frame
    SceUID fd = -1;
    uintptr_t main_lo, main_hi, lo = 0, hi = 0;
    if (!na_thread_stack(na_main_thread, &main_lo, &main_hi)) {
        l_warn("[SAMPLE] the main thread's stack is not known");
        return 0;
    }
    l_info("[SAMPLE] main stack %x-%x", (unsigned)main_lo, (unsigned)main_hi);
    while (1) {
        sceKernelDelayThread(PERIOD_US);
        na_gl_gpu_poll();
        if (written >= MAX_FILE || na_sample_frame_us < slow || na_sample_frame < 600) continue; // loading is slow too, but is another matter
        uintptr_t sp = na_sample_stage_sp;
        if (na_sample_stage && sp > main_lo && sp < main_hi) sample(0, na_main_thread, sp, main_lo);
        if (na_sample_render_tid && na_sample_render_tid != na_main_thread && (hi || na_thread_stack(na_sample_render_tid, &lo, &hi)))
            sample(1, na_sample_render_tid, hi, lo);
        if (used < sizeof(buf) / 2) continue;
        if (fd < 0) fd = sceIoOpen(DATA_PATH "muestras.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
        if (fd < 0 || sceIoWrite(fd, buf, used) != (int)used) written = MAX_FILE;
        else written += used;
        used = 0;
        if (written < MAX_FILE) continue;
        if (fd >= 0) sceIoClose(fd);
        l_info("[SAMPLE] file complete");
    }
    return 0;
}

void na_sample_start(void) {
    // above the game's threads: it must run while they keep the three cores busy
    SceUID t = sceKernelCreateThread("sampler", na_measure ? sampler : poller, 0x10000100 - 20, 0x4000, 0, 0, NULL);
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) l_warn("[SAMPLE] no thread: 0x%x", t);
}
#else
void na_sample_start(void) {
    SceUID t = sceKernelCreateThread("sampler", poller, 0x10000100 - 20, 0x4000, 0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
}
#endif
