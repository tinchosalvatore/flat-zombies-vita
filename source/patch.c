/*
 * Copyright (C) 2023 Volodymyr Atamanenko
 * Copyright (C) 2026 Vita port contributors
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

/**
 * @file  patch.c
 * @brief Hooks into libunity.so/libil2cpp.so.
 *
 * Neither library uses the ARM kuser helpers (checked: no 0xFFFF0FC0 /
 * 0xFFFF0FA0 literals), so unlike older ports nothing needs patching for
 * atomics. Game-specific hooks (input through CrossPlatformInputManager,
 * see docs/ninja-arashi/NOTES.md) go here.
 */

#include <kubridge.h>
#include <so_util/so_util.h>
#include <string.h>

#include "na_modules.h"
#include "na_tune.h"

void na_lookup_start(void); // na_lookup.c
void na_alloc_start(void);  // na_alloc.c
#include "utils/logger.h"

/*
 * Between the game's thread and the render thread Unity keeps a command buffer
 * of 32 MB, a constant in the code (U+4888cc: mov.w r3, #0x2000000). The Vita
 * has no such memory to spare, and the game draws about 200 things per frame:
 * 4 MB (mov.w r3, #0x400000).
 */
int ku_compat_emulated(void); // ku_compat.c

static void small_command_buffer(void) {
    static const uint8_t old[4] = { 0x4F, 0xF0, 0x00, 0x73 }, new[4] = { 0x4F, 0xF4, 0x80, 0x03 };
    void *at = (void *)((uintptr_t)na_libs[NA_LIB_UNITY].load_addr + 0x4888cc);
    if (!na_libs[NA_LIB_UNITY].loaded || memcmp(at, old, 4) != 0) {
        l_warn("[PATCH] command buffer: not the expected code, left at 32 MB");
        return;
    }
    kuKernelCpuUnrestrictedMemcpy(at, new, 4);
    // Vita3K accepts that call without writing; there the code is writable
    int direct = memcmp(at, old, 4) == 0 && ku_compat_emulated();
    if (direct) memcpy(at, new, 4);
    if (memcmp(at, new, 4) == 0) l_info("[PATCH] command buffer of the render thread: 4 MB%s", direct ? " (written directly)" : "");
    else l_error("[PATCH] command buffer: the write did not take, left at 32 MB");
}

/*
 * LoadingFirstScene gives the first scene 10 seconds (I+b80384: movt r7, #0x4120, 10.0f) and then
 * shows "error #142" and asks to install the game again. Here the scene takes a little longer and
 * loads all the same: 600 seconds (0x4416). An error that isn't the clock's is still shown.
 */
static void patient_first_scene(void) {
    static const uint32_t old = 0xE3447120, new = 0xE3447416;
    uint32_t *at = (uint32_t *)((uintptr_t)na_libs[NA_LIB_IL2CPP].load_addr + 0xb80384);
    if (!na_libs[NA_LIB_IL2CPP].loaded || *at != old) {
        l_warn("[PATCH] first scene's time limit: not the expected code, left alone");
        return;
    }
    kuKernelCpuUnrestrictedMemcpy(at, &new, 4);
    if (*(volatile uint32_t *)at == old && ku_compat_emulated()) *at = new;
    l_info("[PATCH] first scene's time limit: %s", *(volatile uint32_t *)at == new ? "600 s" : "the write did not take");
}

void so_patch(void) {
    small_command_buffer();
    patient_first_scene();
    na_tune_early();
    na_lookup_start();
    na_alloc_start();
    for (int i = 0; i < NA_LIB_COUNT; i++)
        if (na_libs[i].loaded) so_flush_caches(&na_libs[i].mod);
}
