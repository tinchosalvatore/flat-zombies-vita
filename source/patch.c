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
 * see docs/NOTES.md) go here.
 */

#include <kubridge.h>
#include <so_util/so_util.h>
#include <string.h>

#include "na_modules.h"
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

void so_patch(void) {
    small_command_buffer();
    for (int i = 0; i < NA_LIB_COUNT; i++)
        if (na_libs[i].loaded) so_flush_caches(&na_libs[i].mod);
}
