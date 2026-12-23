/*
 * Can a thread be stopped and its registers read? That is what IL2CPP's
 * garbage collector needs and does with signals on Android. The kernel has
 * calls for it, made for Sony's own VMs; whether a homebrew may use them is
 * only known by trying, so the start-up log says it.
 */

#include "na_suspend.h"
#include "utils/logger.h"

#include <psp2/kernel/threadmgr.h>
#include <string.h>

int sceKernelSuspendThreadForVM(SceUID tid);
int sceKernelResumeThreadForVM(SceUID tid);
int sceKernelGetThreadContextForVM(SceUID tid, void *cpu, void *vfp);

static volatile uint32_t probe_count;
static volatile int probe_stop;

static int probe_thread(SceSize n, void *arg) {
    while (!probe_stop) {
        probe_count++;
        if ((probe_count & 0xFFFF) == 0) sceKernelDelayThread(100);
    }
    return 0;
}

void na_suspend_probe(void) {
    // room to spare: the exact sizes are not documented
    static uint32_t cpu[64] __attribute__((aligned(16))), vfp[128] __attribute__((aligned(16)));
    SceUID t = sceKernelCreateThread("suspend_probe", probe_thread, 0xA0, 0x4000, 0, 0, NULL);
    if (t < 0) return;
    SceKernelThreadInfo info;
    memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    sceKernelGetThreadInfo(t, &info);
    sceKernelStartThread(t, 0, NULL);
    sceKernelDelayThread(5000);
    int r1 = sceKernelSuspendThreadForVM(t);
    uint32_t c1 = probe_count;
    sceKernelDelayThread(5000);
    uint32_t c2 = probe_count;
    int r2 = sceKernelGetThreadContextForVM(t, cpu, vfp);
    int r3 = sceKernelResumeThreadForVM(t);
    sceKernelDelayThread(5000);
    uint32_t c3 = probe_count;
    probe_stop = 1;
    sceKernelWaitThreadEnd(t, NULL, NULL);
    sceKernelDeleteThread(t);
    uintptr_t lo = (uintptr_t)info.stack;
    l_info("[SUSPEND] suspend 0x%x (%s), context 0x%x, resume 0x%x (%s); sp %08x, stack %08x+%x (%s)", r1,
           c1 == c2 ? "stopped" : "STILL RUNNING", r2, r3, c3 != c2 ? "runs again" : "DID NOT RESUME",
           (unsigned)cpu[13], (unsigned)lo, (unsigned)info.stackSize,
           cpu[13] >= lo && cpu[13] < lo + info.stackSize ? "sp ok" : "SP WRONG");
}
