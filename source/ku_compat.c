/*
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

/**
 * @file  ku_compat.c
 * @brief kubridge calls that Vita3K 0.2.1 lacks, on top of those it has.
 *
 * so_util loads the libraries with kuKernelAllocMemBlock() at fixed
 * addresses. Vita3K emulates kubridge, but only MemReserve/MemCommit/
 * MemProtect and the exception handlers. The linker sends the calls here
 * (-Wl,--wrap, see CMakeLists.txt), so the so_util submodule stays as it is.
 *
 * On a console the original function is used, as in the reference port. Only
 * when it does not hand out the block that was asked for (an unimplemented
 * import returns garbage) is the memory reserved and committed instead.
 */

#include <stdint.h>
#include <string.h>

#include <psp2/kernel/sysmem.h>
#include <kubridge.h>

#include "utils/logger.h"

SceUID __real_kuKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size,
                                    SceKernelAllocMemBlockKernelOpt *opt);
void __real_kuKernelFlushCaches(const void *ptr, SceSize len);
int __real_kuKernelRegisterAbortHandler(KuKernelAbortHandler handler, KuKernelAbortHandler *old,
                                        KuKernelAbortHandlerOpt *opt);
void __real_kuKernelReleaseAbortHandler(void);
int __real_sceKernelGetMemBlockBase(SceUID uid, void **base);

#define MAX_BLOCKS 32
static struct { SceUID uid; void *base; } blocks[MAX_BLOCKS];
static int n_blocks = 0;
static int use_reserve = 0; // set once the original call has failed

int __wrap_sceKernelGetMemBlockBase(SceUID uid, void **base) {
    for (int i = 0; i < n_blocks; i++)
        if (blocks[i].uid == uid) {
            *base = blocks[i].base;
            return 0;
        }
    return __real_sceKernelGetMemBlockBase(uid, base);
}

SceUID __wrap_kuKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size,
                                    SceKernelAllocMemBlockKernelOpt *opt) {
    void *want = opt ? (void *)opt->field_C : NULL;
    SceUID real = -1;
    if (!use_reserve) {
        void *base = NULL;
        real = __real_kuKernelAllocMemBlock(name, type, size, opt);
        if (real > 0 && __real_sceKernelGetMemBlockBase(real, &base) >= 0 && (!want || base == want))
            return real;
    }
    if (!want || n_blocks >= MAX_BLOCKS) return real < 0 ? real : -1;

    void *addr = want;
    SceUID uid = kuKernelMemReserve(&addr, size, type);
    if (uid < 0 || addr != want) {
        l_error("[ku] %s: kuKernelAllocMemBlock 0x%x, kuKernelMemReserve(%p, 0x%x) 0x%x at %p", name, real, want,
                (unsigned)size, uid, addr);
        return uid < 0 ? uid : -1;
    }
    int r = kuKernelMemCommit(addr, size, KU_KERNEL_PROT_READ | KU_KERNEL_PROT_WRITE, NULL);
    if (r < 0) {
        l_error("[ku] %s: kuKernelMemCommit(%p, 0x%x) 0x%x", name, addr, (unsigned)size, r);
        return r;
    }
    if (!use_reserve) {
        use_reserve = 1;
        l_warn("[ku] kuKernelAllocMemBlock not available (0x%x): using MemReserve/MemCommit (Vita3K?)", real);
    }
    blocks[n_blocks].uid = uid;
    blocks[n_blocks].base = addr;
    n_blocks++;
    return uid;
}

void __wrap_kuKernelFlushCaches(const void *ptr, SceSize len) {
    // The emulator translates code when it first runs: nothing to flush
    if (!use_reserve) __real_kuKernelFlushCaches(ptr, len);
}

// Same context layout in both APIs (kubridge.h); "abort" is the older one
int __wrap_kuKernelRegisterAbortHandler(KuKernelAbortHandler handler, KuKernelAbortHandler *old,
                                        KuKernelAbortHandlerOpt *opt) {
    if (!use_reserve) return __real_kuKernelRegisterAbortHandler(handler, old, opt);
    KuKernelExceptionHandlerOpt eopt = { sizeof(eopt) };
    return kuKernelRegisterExceptionHandler(KU_KERNEL_EXCEPTION_TYPE_DATA_ABORT, (KuKernelExceptionHandler)handler,
                                            (KuKernelExceptionHandler *)old, &eopt);
}

void __wrap_kuKernelReleaseAbortHandler(void) {
    if (!use_reserve) __real_kuKernelReleaseAbortHandler();
    else kuKernelReleaseExceptionHandler(KU_KERNEL_EXCEPTION_TYPE_DATA_ABORT);
}

int ku_compat_emulated(void) { return use_reserve; }

// Whether kubridge's memory functions really work (see init.c)
int ku_compat_probe(void) {
    void *addr = (void *)0x98000000;
    SceUID uid = kuKernelMemReserve(&addr, 0x100000, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW);
    if (uid < 0 || addr != (void *)0x98000000) {
        l_warn("[ku] probe: kuKernelMemReserve 0x%x at %p", uid, addr);
        return 0;
    }
    int r = kuKernelMemCommit(addr, 0x1000, KU_KERNEL_PROT_READ | KU_KERNEL_PROT_WRITE, NULL);
    int ok = r >= 0;
    if (ok) {
        *(volatile uint32_t *)addr = 0x12345678;
        ok = *(volatile uint32_t *)addr == 0x12345678;
        kuKernelMemDecommit(addr, 0x1000);
    }
    int f = sceKernelFreeMemBlock(uid);
    l_info("[ku] probe: commit 0x%x, free 0x%x: %s", r, f, ok ? "works" : "does not work");
    return ok;
}
