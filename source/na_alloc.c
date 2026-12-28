/*
 * Who makes garbage. With asignaciones.txt, every allocation of C# (GC_malloc_kind and GC_gcj_malloc) is added to the
 * nearest methods of the game found on the stack. Test only: it is slow. Offsets of Flat Zombies 2.0.8.
 */
#include "na_modules.h"
#include "na_threads.h"
#include "utils/logger.h"
#include "utils/utils.h"

#ifndef NA_RELEASE
#include <psp2/kernel/threadmgr.h>
#include <string.h>

int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest);
extern int na_main_thread;
#define SLOTS 2048
static struct { uint32_t who, next, bytes, n; } table[SLOTS];
static uintptr_t base;
static int on = 0;
static uint32_t total = 0, times = 0;
__attribute__((used)) uintptr_t na_alloc_rest, na_alloc_gcj_rest, na_alloc_typed_rest;
void *alloc_stub(uint32_t size, int kind);
void *gcj_stub(uint32_t size, void *klass);
void *typed_stub(uint32_t size, void *klass);

__attribute__((used)) void na_alloc_note(uint32_t size, uint32_t *sp) {
    if (sceKernelGetThreadId() != na_main_thread) return;
    static uintptr_t lo = 0, hi = 0;
    if (!hi && !na_thread_stack(na_main_thread, &lo, &hi)) return;
    uint32_t found[2] = { 0, 0 };
    for (int i = 0, k = 0; i < 500 && k < 2 && (uintptr_t)&sp[i] < hi - 4; i++) {
        uint32_t v = sp[i] - base;
        // Assembly-CSharp only; a word that follows a call
        if (v < 0xa57028 || v >= 0xd90000 || (v & 3) || (*(uint32_t *)(base + v - 4) & 0x0F000000) != 0x0B000000) continue;
        found[k++] = v;
    }
    total += size;
    times++;
    for (uint32_t h = (found[0] * 31 + found[1]) % SLOTS, k = 0; k < 64; k++, h = (h + 1) % SLOTS) {
        if (table[h].n && (table[h].who != found[0] || table[h].next != found[1])) continue;
        table[h].who = found[0];
        table[h].next = found[1];
        table[h].bytes += size;
        table[h].n++;
        return;
    }
}
#define NOTE " push {r0-r3, r12, lr}\n add r1, sp, #24\n bl na_alloc_note\n pop {r0-r3, r12, lr}\n push {r4, r5, r6, lr}\n"
__asm__(".text\n.arm\n.align 2\n"
        ".type alloc_stub, %function\nalloc_stub:" NOTE " mov r4, r1\n ldr r12, =na_alloc_rest\n ldr pc, [r12]\n"
        ".type gcj_stub, %function\ngcj_stub:" NOTE " ldr r12, =na_alloc_gcj_rest\n ldr r12, [r12]\n ldr r6, [r12, #0x1D4]\n bx r12\n"
        ".type typed_stub, %function\ntyped_stub:" NOTE " ldr r12, =na_alloc_typed_rest\n ldr r12, [r12]\n ldr r6, [r12, #0x1D4]\n bx r12\n.ltorg\n");

void na_alloc_start(void) {
    if (!file_exists(DATA_PATH "asignaciones.txt")) return;
    base = na_libs[NA_LIB_IL2CPP].load_addr;
    static const uint32_t old[2] = { 0xE92D4070, 0xE1A04001 }, old2[2] = { 0xE92D4070, 0xE59F61D0 };
    on = na_tune_redirect(0x9fd4f4, old, alloc_stub, &na_alloc_rest) && na_tune_redirect(0xa01ca4, old2, gcj_stub, &na_alloc_gcj_rest) &&
         na_tune_redirect(0x9f4ecc, old2, typed_stub, &na_alloc_typed_rest);
    l_info("[ALLOC] garbage by method: %s", on ? "yes" : "no");
}

void na_alloc_report(void) {
    if (!on) return;
    l_info("[ALLOC] %u KB in %u pieces", (unsigned)total / 1024, (unsigned)times);
    for (int k = 0; k < 16; k++) {
        int best = -1;
        for (int i = 0; i < SLOTS; i++)
            if (table[i].bytes && (best < 0 || table[i].bytes > table[best].bytes)) best = i;
        if (best < 0 || table[best].bytes < 2048) break;
        l_info("[ALLOC] %7u B in %5u: I+%x < I+%x", (unsigned)table[best].bytes, (unsigned)table[best].n, (unsigned)table[best].who, (unsigned)table[best].next);
        table[best].bytes = 0;
    }
    memset(table, 0, sizeof(table));
    total = times = 0;
}
#else
void na_alloc_start(void) {}
void na_alloc_report(void) {}
#endif
