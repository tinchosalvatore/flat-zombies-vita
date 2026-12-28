/*
 * The game's own settings, changed for the Vita's processor. Addresses of 2.0.8; each
 * value is checked before it is written, and each change has a file that
 * leaves it out (docs/test-files.md), to tell on the console which one does what.
 */
#include "na_tune.h"
#include "na_game.h"
void na_spawn_start(void); // na_spawn.c
void na_spawn_report(void);
void na_lookup_report(void); // na_lookup.c
void na_alloc_report(void);  // na_alloc.c
#include "na_modules.h"
#include "na_sample.h"
#include "na_stats.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <kubridge.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>

int ku_compat_emulated(void); // ku_compat.c

/*
 * Physics step. The game asks for one every 20 ms of its time, which runs 1.25 times
 * faster than ours: a frame of 80 ms needs five steps, that make it longer still.
 * While frames are slow the step is longer instead, so the action keeps its speed.
 */
#define TICKS_PER_MS 141120        // Unity's rational time
#define STEP_20MS 2822399
static int64_t *step_ticks = NULL; // TimeManager +72, +124: steps per second
static float *step_rate;
static int step_ms = 20, forced_ms = 0;
static uint32_t steps_changed = 0;

static void set_step(int ms) {
    if (ms == step_ms) return;
    *step_ticks = ms == 20 ? STEP_20MS : (int64_t)ms * TICKS_PER_MS;
    *step_rate = 1000.0f / ms;
    step_ms = ms;
    steps_changed++;
}

void na_tune_frame(void) {
    static float avg = 16.7f;
    if (!step_ticks) return;
    static uint64_t last = 0;
    uint64_t now = sceKernelGetProcessTimeWide();
    float ms = last ? (now - last) / 1000.0f : 16.7f;
    last = now;
    if (ms > 150) ms = 150; // a load or a collection says nothing about the next frames
    avg += (ms - avg) * 0.15f;
    if (forced_ms) set_step(forced_ms);
    // with some distance between going up and coming back
    else if (step_ms == 20) { if (avg > 30) set_step(avg > 52 ? 40 : 30); }
    else if (step_ms == 30) { if (avg > 52) set_step(40); else if (avg < 25) set_step(20); }
    else if (avg < 44) set_step(avg < 25 ? 20 : 30);
}

/*
 * AnimationClip.SampleAnimation and .events: the player's hands call both on every frame of an
 * animation. The events are copied into new objects each time; they never
 * change, so the first copy is kept. The first is only timed.
 */
static uint32_t sample_n = 0, sample_us = 0, events_n = 0, events_made = 0;
__attribute__((used)) uintptr_t na_tune_sample_rest, na_tune_events_rest;
void sample_real(void *clip, void *object, float time, void *method) __attribute__((pcs("aapcs")));
void *events_real(void *clip, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type sample_real, %function\nsample_real: push {r4, r5, r6, lr}\n sub sp, sp, #8\n ldr r12, =na_tune_sample_rest\n ldr pc, [r12]\n"
        ".type events_real, %function\nevents_real: push {r4, lr}\n sub sp, sp, #8\n ldr r12, =na_tune_events_rest\n ldr pc, [r12]\n.ltorg\n");

__attribute__((pcs("aapcs"))) static void sample_na(void *clip, void *object, float time, void *method) {
    uint64_t t = sceKernelGetProcessTimeWide();
    sample_real(clip, object, time, method);
    sample_us += (uint32_t)(sceKernelGetProcessTimeWide() - t);
    sample_n++;
}

static uint32_t (*handle_new)(void *, int);
static void (*handle_free)(uint32_t);
static void *events_na(void *clip, void *method) {
    // Handles keep the collector from freeing either one, so an address stays the same clip
    static struct { void *clip, *native, *events; uint32_t h1, h2; } kept[24];
    static int next = 0;
    events_n++;
    void *native = clip ? *(void **)((uint8_t *)clip + 8) : NULL;
    if (!native || sceKernelGetThreadId() != na_main_thread) return events_real(clip, method);
    for (int i = 0; i < 24; i++)
        if (kept[i].clip == clip && kept[i].native == native) return kept[i].events;
    void *events = events_real(clip, method);
    events_made++;
    if (!events) return events;
    int i = next++ % 24;
    if (kept[i].clip) {
        handle_free(kept[i].h1);
        handle_free(kept[i].h2);
    }
    kept[i].clip = clip;
    kept[i].native = native;
    kept[i].events = events;
    kept[i].h1 = handle_new(clip, 0);
    kept[i].h2 = handle_new(events, 0);
    return events;
}

/*
 * Animator.parameters: when a dead zombie's ragdoll is turned off the game goes through it calling this
 * up to six times per parameter, and each call makes the whole array again (100 to 200 ms in all, a hitch per dead zombie on
 * the console). It is only read, so the array is made once per frame and animator.
 */
extern volatile int na_egl_swap_count;
static uint32_t params_n = 0, params_made = 0;
__attribute__((used)) uintptr_t na_tune_params_rest;
void *params_real(void *animator, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type params_real, %function\nparams_real: push {r4, r5, r11, lr}\n ldr r12, =na_tune_params_rest\n ldr r12, [r12]\n"
        " ldr r4, [r12, #0x84]\n bx r12\n.ltorg\n");

static void *params_na(void *animator, void *method) {
    static void *animator_kept = NULL, *native_kept = NULL, *array = NULL;
    static uint32_t handle = 0;
    static int frame = -1;
    params_n++;
    void *native = animator ? *(void **)((uint8_t *)animator + 8) : NULL;
    if (!native || sceKernelGetThreadId() != na_main_thread) return params_real(animator, method);
    if (array && frame == na_egl_swap_count && animator_kept == animator && native_kept == native) return array;
    void *made = params_real(animator, method);
    params_made++;
    if (handle) handle_free(handle);
    handle = made ? handle_new(made, 0) : 0;
    array = made;
    animator_kept = animator;
    native_kept = native;
    frame = na_egl_swap_count;
    return made;
}

/*
 * A shot that goes through many zombies took 100 to 250 ms: each pellet and each body it crosses adds a hole
 * and its blood. Past HITS_US in one frame, the damage of the rest goes on as always, without holes or blood. For the hole, the
 * game has a way out of its own (its option without holes): the same point is returned.
 */
#define HITS_US 9000
static uint32_t hits_n = 0, hits_skipped = 0;
__attribute__((used)) uintptr_t na_tune_hole_rest, na_tune_effect_rest;
__attribute__((used)) int na_tune_hits_over(void) {
    static int frame = -1;
    static uint64_t since;
    uint64_t now = sceKernelGetProcessTimeWide();
    hits_n++;
    if (frame != na_egl_swap_count) {
        frame = na_egl_swap_count;
        since = now;
        return 0;
    }
    if (now - since < HITS_US) return 0;
    hits_skipped++;
    return 1;
}
void hole_stub(void);
void effect_stub(void);
__asm__(".text\n.arm\n.align 2\n"
        ".type hole_stub, %function\nhole_stub: push {r0-r3, r12, lr}\n bl na_tune_hits_over\n cmp r0, #0\n pop {r0-r3, r12, lr}\n"
        " ldrne r1, [sp]\n strne r3, [r0]\n strne r1, [r0, #4]\n bxne lr\n"
        " push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #4\n ldr r12, =na_tune_hole_rest\n ldr pc, [r12]\n"
        ".type effect_stub, %function\neffect_stub: push {r0-r3, r12, lr}\n bl na_tune_hits_over\n cmp r0, #0\n pop {r0-r3, r12, lr}\n"
        " bxne lr\n"
        " sub sp, sp, #12\n push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n ldr r12, =na_tune_effect_rest\n ldr pc, [r12]\n.ltorg\n");

// Box2D asks for one per body and step: single precision, good to about 1e-7
// (-ffast-math would join the three steps of the subtraction and lose it)
__attribute__((pcs("aapcs"), optimize("no-fast-math"))) void na_sincosf(float x, float *s, float *c) {
    if (!(x > -4000.0f && x < 4000.0f)) { sincosf(x, s, c); return; }
    int q = (int)(x * 0.636619772f + (x < 0 ? -0.5f : 0.5f));
    float k = (float)q, r = ((x - k * 1.5703125f) - k * 4.837512969970703125e-4f) - k * 7.54978995489188216e-8f;
    float z = r * r;
    float a = r + r * z * (-1.6666654611e-1f + z * (8.3321608736e-3f - z * 1.9515295891e-4f));
    float b = 1.0f - 0.5f * z + z * z * (4.166664568298827e-2f + z * (-1.388731625493765e-3f + z * 2.443315711809948e-5f));
    float sn = q & 1 ? b : a, cs = q & 1 ? a : b;
    *s = q & 2 ? -sn : sn;
    *c = (q + 1) & 2 ? -cs : cs;
}

// Sends an ARM function of libil2cpp to ours; its first two instructions must be `old`
int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest) {
    uint32_t *at = (uint32_t *)(na_libs[NA_LIB_IL2CPP].load_addr + offset);
    if (memcmp(at, old, 8) != 0) {
        l_warn("[TUNE] I+%x: not the expected code", (unsigned)offset);
        return 0;
    }
    *rest = (uintptr_t)(at + 2);
    __sync_synchronize();
    uint32_t jump[2] = { 0xE51FF004, (uint32_t)(uintptr_t)to }; // ldr pc, [pc, #-4]
    kuKernelCpuUnrestrictedMemcpy(at, jump, 8);
    if (memcmp(at, jump, 8) != 0 && ku_compat_emulated()) memcpy(at, jump, 8);
    kuKernelFlushCaches(at, 8);
    return memcmp(at, jump, 8) == 0;
}

/*
 * Sprites. For each one drawn, U+2522c0 makes a table of shader properties, puts the same four constant
 * vectors in it, hands it to the graphics device and destroys it: some ten trips to the memory
 * manager. No two sprites share a texture in this game, so that is 100 to 300 times per frame.
 * The table is made once, with the game's functions, at the first sprite, and used for all.
 * The code is changed before the game runs: Vita3K would go on with what it has translated.
 */
typedef struct { void *data; uint32_t label, size, capacity; } unity_array; // capacity: bit 0 set, memory not its own
typedef struct {
    uintptr_t vtable;
    uint16_t label, pad;
    int refs;
    unity_array names, entries, values; // of 4, 8 and 1 bytes
    uint32_t rest[18];
    uint8_t flag, room[31];
} __attribute__((aligned(16))) unity_sheet;
_Static_assert(__builtin_offsetof(unity_sheet, flag) == 132, "layout of the property table");
static unity_sheet sprite_sheet;
__attribute__((used)) unity_sheet na_tune_empty_sheet;
__attribute__((used)) uintptr_t na_tune_sprite_rest;
static uint32_t sprite_n = 0;

static void empty_sheet(unity_sheet *s, uintptr_t unity) {
    memset(s, 0, sizeof(*s));
    s->vtable = *(uintptr_t *)(unity + 0xf29a40) + 8;
    s->label = s->names.label = s->entries.label = s->values.label = 1;
    s->refs = s->names.capacity = s->entries.capacity = s->values.capacity = 1;
    s->flag = 1;
}

static int keep_array(unity_array *a, int item) {
    void *own = malloc(a->size * item + 16);
    if (!own) return 0;
    memcpy(own, a->data, a->size * item);
    a->data = own; // the game's memory may be meant for short use
    a->capacity |= 1;
    return 1;
}

static int make_sprite_sheet(uintptr_t unity) {
    static const float v[4][4] = { { 1, 1, 1, 1 }, { 1, 1, -1, 0 }, { 1, 1, 1, 1 }, { 1, 1, 0, 0 } };
    void (*reserve)(void *, int) = (void *)(unity + 0x34f204 + 1);
    void (*set_vector)(void *, uintptr_t, const float *, int) = (void *)(unity + 0x352198 + 1);
    void (*destroy)(void *) = (void *)(unity + 0x352004 + 1);
    static unity_sheet made;
    empty_sheet(&na_tune_empty_sheet, unity);
    empty_sheet(&made, unity);
    reserve(&made, 4);
    for (int i = 0; i < 4; i++) set_vector(&made, *(uintptr_t *)(unity + 0xf41ae0 + 4 * i), v[i], 0);
    sprite_sheet = made;
    int ok = made.names.size == 4 && made.entries.size >= 4 && made.entries.size <= 5 && made.values.size == 64 &&
             keep_array(&sprite_sheet.names, 4) && keep_array(&sprite_sheet.entries, 8) && keep_array(&sprite_sheet.values, 1);
    l_info("[TUNE] sprite properties: %u names, %u entries, %u bytes", (unsigned)made.names.size,
           (unsigned)made.entries.size, (unsigned)made.values.size);
    if (ok) destroy(&made);
    else sprite_sheet = made; // stays in the game's memory
    return ok;
}

__attribute__((used)) void na_tune_sprite(void *device) {
    static volatile int ready = 0;
    if (!ready) {
        make_sprite_sheet(na_libs[NA_LIB_UNITY].load_addr);
        __sync_synchronize();
        ready = 1;
    }
    sprite_n++;
    void (*set_properties)(void *, void *) = (*(void (***)(void *, void *))device)[0x10c / 4];
    set_properties(device, &sprite_sheet);
}
// r11: the device; r4: the table that the rest of the function destroys
void na_tune_sprite_stub(void);
__asm__(".text\n.arm\n.align 2\n.type na_tune_sprite_stub, %function\nna_tune_sprite_stub:\n"
        " mov r0, r11\n ldr r4, =na_tune_empty_sheet\n bl na_tune_sprite\n ldr r12, =na_tune_sprite_rest\n ldr pc, [r12]\n.ltorg\n");

/*
 * Consecutive sprites with the same material. The loop over what is drawn (U+77776c) applies the
 * material again whenever the next object can't join the batch: in this game, for every sprite, as
 * each has a texture of its own. That was a quarter of the time of the loop on the console, and in
 * about half of the cases the material, the shader, the flags, the lights and the stencil were
 * those already set. U+778500 is where only the object's own properties are left to differ. Those
 * (texture, colour) go with each draw (U+252510), after the material, so for sprites it is enough
 * to close the batch and go on by the way for "nothing changed" (U+777e0c). If the two sprites
 * don't set the same properties, one could be left from the sprite before: then all is applied.
 */
__attribute__((used)) uintptr_t na_tune_pass_exits[3]; // nothing changed, apply, the code that follows
static uint32_t pass_kept = 0, pass_applied = 0;

static const unity_sheet *sprite_properties(const uint8_t *node, uintptr_t draw, int *is_sprite) {
    *is_sprite = *(const uintptr_t *)(node + 360) == draw;
    return *is_sprite ? *(const unity_sheet *const *)(*(const uintptr_t *)(node + 356) + 8) : NULL;
}

// sp: the loop's variables. The object drawn last is the one of the item at +1216
__attribute__((used)) int na_tune_same_pass(uint32_t *sp, const uint8_t *node) {
    uintptr_t unity = na_libs[NA_LIB_UNITY].load_addr, draw = unity + 0x2522c0 + 1;
    const uint8_t *before = *(const uint8_t *const *)(uintptr_t)sp[88 / 4] + sp[1216 / 4] * 388;
    int now_sprite, was_sprite;
    const unity_sheet *a = sprite_properties(node, draw, &now_sprite), *b = sprite_properties(before, draw, &was_sprite);
    int same = now_sprite && was_sprite;
    if (same && a != b)
        same = a && b && a->names.size == b->names.size && a->entries.size == b->entries.size &&
               memcmp(a->names.data, b->names.data, a->names.size * 4) == 0 &&
               memcmp(a->entries.data, b->entries.data, a->entries.size * 8) == 0;
    if (!same) {
        pass_applied++;
        return 0;
    }
    pass_kept++;
    if (sp[1020 / 4]) { // the batch so far, as U+777d98 does
        void (*flush)(void *, uintptr_t, uint32_t, uint32_t) = (void *)(unity + 0x774500);
        flush((uint8_t *)sp + 836, sp[1012 / 4], sp[1020 / 4], sp[1056 / 4]);
        sp[1020 / 4] = 0;
    }
    return 1;
}
void na_tune_pass_stub(void);
__asm__(".text\n.arm\n.align 2\n.type na_tune_pass_stub, %function\nna_tune_pass_stub:\n"
        " bne 1f\n push {r0-r3, r12, lr}\n add r0, sp, #24\n mov r1, r10\n bl na_tune_same_pass\n cmp r0, #0\n"
        " pop {r0-r3, r12, lr}\n ldr r1, =na_tune_pass_exits\n ldrne pc, [r1]\n ldr pc, [r1, #4]\n"
        "1: ldr r1, [sp, #1184]\n ldr r0, =na_tune_pass_exits\n ldr pc, [r0, #8]\n.ltorg\n");

static void keep_pass(uintptr_t unity) {
    if (file_exists(DATA_PATH "sin_pase.txt")) {
        l_info("[TUNE] left out by sin_pase.txt");
        return;
    }
    uint32_t *at = (uint32_t *)(unity + 0x778500);
    static const uint32_t old[2] = { 0x0AFFFE24, 0xE59D14A0 }; // beq U+777d98; ldr r1, [sp, #1184]
    if (memcmp(at, old, 8) != 0) {
        l_warn("[TUNE] same material: not the expected code (%x %x)", (unsigned)at[0], (unsigned)at[1]);
        return;
    }
    na_tune_pass_exits[0] = unity + 0x777e0c;
    na_tune_pass_exits[1] = unity + 0x777d98;
    na_tune_pass_exits[2] = unity + 0x778508;
    __sync_synchronize();
    uint32_t jump[2] = { 0xE51FF004, (uint32_t)(uintptr_t)na_tune_pass_stub }; // ldr pc, [pc, #-4]
    kuKernelCpuUnrestrictedMemcpy(at, jump, 8);
    if (memcmp(at, jump, 8) != 0 && ku_compat_emulated()) memcpy(at, jump, 8);
    kuKernelFlushCaches(at, 8);
    l_info("[TUNE] same material not applied again: %s", memcmp(at, jump, 8) == 0 ? "yes" : "the write did not take");
}

/*
 * Pieces of zombies. Each piece has its own copy of the material "Custom/HoleInBodyMobile" (where
 * its wounds are), so the case above never happens for them, and the whole material is applied each
 * time: keywords, shader, blending... all as it was. Of that shader no property is part of the
 * render state: the 17 are uniforms and textures. So with the same shader, keywords and pass, it is enough
 * to hand the new material's table to the graphics device, as is done with the properties of
 * each object, and to go on as if the material were the one before. U+777d6c is where the loop
 * compares the materials; what it checks after that (lights, stencil...) still can apply all.
 * The shader is known by one of its properties; sin_valores.txt leaves this out.
 */
__attribute__((used)) uintptr_t na_tune_values_rest;
static int hole_name = -1; // PositionHole0
static uint32_t values_set = 0, values_equal = 0, values_no = 0;

static int values_every_other = 0; // test (alternar_valores.txt): off in every other screenshot, to compare them in a paused game

static int same_but_values(const uint32_t *a, const uint32_t *b) {
    const unity_sheet *x = (const unity_sheet *)(a + 16), *y = (const unity_sheet *)(b + 16);
    // shader, keywords (+16: 16 bits, then six never written; the bits and their count from +24 on), and
    // the rest of what U+34aa68 reads of a material
    if (a[3] != b[3] || (uint16_t)a[4] != (uint16_t)b[4] || memcmp(a + 6, b + 6, 6 * 4) != 0 || a[14] != b[14] || a[50] != b[50] || a[53] != b[53] || x->flag != y->flag) return 0;
    if (x->names.size != y->names.size || x->entries.size != y->entries.size || x->values.size != y->values.size ||
        memcmp(x->names.data, y->names.data, x->names.size * 4) != 0 ||
        memcmp(x->entries.data, y->entries.data, x->entries.size * 8) != 0) return 0;
    for (uint32_t i = 0; i < x->names.size; i++)
        if (((const int *)x->names.data)[i] == hole_name) return 1;
    return 0;
}

// The material before is at +148, its shader at +128, pass and flags at +144, and at +140 what node +228 says
__attribute__((used)) void na_tune_values(uint32_t *sp) {
    extern volatile int na_egl_swap_count;
    if (values_every_other && ((na_egl_swap_count + 75) / 150) % 2) return;
    const uint32_t *now = (const uint32_t *)(uintptr_t)sp[224 / 4], *before = (const uint32_t *)(uintptr_t)sp[148 / 4];
    if (hole_name < 0 || !now || !before || sp[232 / 4] != sp[128 / 4] || sp[236 / 4] != sp[144 / 4] || sp[240 / 4] != sp[140 / 4]) return;
    if (!same_but_values(now, before)) {
        values_no++;
        return;
    }
    if (sp[1020 / 4]) { // what is waiting to be drawn has the values of before
        void (*flush)(void *, uintptr_t, uint32_t, uint32_t) = (void *)(na_libs[NA_LIB_UNITY].load_addr + 0x774500);
        flush((uint8_t *)sp + 836, sp[1012 / 4], sp[1020 / 4], sp[1056 / 4]);
        sp[1020 / 4] = 0;
    }
    const unity_sheet *x = (const unity_sheet *)(now + 16), *y = (const unity_sheet *)(before + 16);
    if (memcmp(x->values.data, y->values.data, x->values.size) != 0) {
        void *device = (void *)(uintptr_t)sp[188 / 4];
        void (*set_properties)(void *, const void *) = (*(void (***)(void *, const void *))device)[0x10c / 4];
        set_properties(device, x);
        values_set++;
    } else values_equal++;
    sp[148 / 4] = sp[224 / 4];
    sp[(836 + 276) / 4] = sp[224 / 4]; // the batch's material
}
void na_tune_values_stub(void);
__asm__(".text\n.arm\n.align 2\n.type na_tune_values_stub, %function\nna_tune_values_stub:\n"
        " ldr r3, [sp, #148]\n cmp r1, r3\n beq 1f\n push {r0-r3, r12, lr}\n add r0, sp, #24\n bl na_tune_values\n"
        " pop {r0-r3, r12, lr}\n ldr r3, [sp, #148]\n"
        "1: ldr r12, =na_tune_values_rest\n ldr r12, [r12]\n cmp r1, r3\n bx r12\n.ltorg\n");

static void set_only_values(uintptr_t unity) {
    if (file_exists(DATA_PATH "sin_valores.txt")) {
        l_info("[TUNE] left out by sin_valores.txt");
        return;
    }
    uint32_t *at = (uint32_t *)(unity + 0x777d6c);
    static const uint32_t old[2] = { 0xE59D3094, 0xE1510003 }; // ldr r3, [sp, #148]; cmp r1, r3
    if (memcmp(at, old, 8) != 0) {
        l_warn("[TUNE] values of the material: not the expected code (%x %x)", (unsigned)at[0], (unsigned)at[1]);
        return;
    }
    na_tune_values_rest = unity + 0x777d74;
    values_every_other = file_exists(DATA_PATH "alternar_valores.txt");
    __sync_synchronize();
    uint32_t jump[2] = { 0xE51FF004, (uint32_t)(uintptr_t)na_tune_values_stub };
    kuKernelCpuUnrestrictedMemcpy(at, jump, 8);
    if (memcmp(at, jump, 8) != 0 && ku_compat_emulated()) memcpy(at, jump, 8);
    kuKernelFlushCaches(at, 8);
    l_info("[TUNE] only the values of materials alike: %s", memcmp(at, jump, 8) == 0 ? "yes" : "the write did not take");
}

/*
 * Why the material is applied: what differs from the sprite before (medir_materiales.txt).
 * U+777d98 is reached by every object that doesn't go on with the state already set.
 */
__attribute__((used)) uintptr_t na_tune_apply_rest;
static uint32_t why[6]; // all, material, shader, pass and flags, +240, none of them
#define SEEN 40
static struct { const uint32_t *mat; uint32_t shader, n; } seen[SEEN];
__attribute__((used)) void na_tune_apply_count(const uint32_t *sp) {
    int m = sp[224 / 4] != sp[148 / 4], s = sp[232 / 4] != sp[128 / 4], f = sp[236 / 4] != sp[144 / 4], l = sp[240 / 4] != sp[140 / 4];
    why[0]++;
    why[1] += m;
    why[2] += s;
    why[3] += f;
    why[4] += l;
    why[5] += !(m | s | f | l);
    for (int i = 0; i < SEEN; i++) {
        if (seen[i].mat && (seen[i].mat != (const uint32_t *)(uintptr_t)sp[224 / 4] || seen[i].shader != sp[232 / 4])) continue;
        seen[i].mat = (const uint32_t *)(uintptr_t)sp[224 / 4];
        seen[i].shader = sp[232 / 4];
        seen[i].n++;
        break;
    }
}
void na_tune_apply_stub(void);
__asm__(".text\n.arm\n.align 2\n.type na_tune_apply_stub, %function\nna_tune_apply_stub:\n"
        " push {r0-r3, r12, lr}\n add r0, sp, #24\n bl na_tune_apply_count\n pop {r0-r3, r12, lr}\n"
        " ldr r2, =na_tune_apply_rest\n ldr r2, [r2]\n str r2, [sp, #-4]\n ldr r2, [sp, #1020]\n cmp r2, #0\n ldr pc, [sp, #-4]\n.ltorg\n");

static void count_applied(uintptr_t unity) {
    if (!file_exists(DATA_PATH "medir_materiales.txt")) return;
    uint32_t *at = (uint32_t *)(unity + 0x777d98);
    static const uint32_t old[2] = { 0xE59D23FC, 0xE3520000 }; // ldr r2, [sp, #1020]; cmp r2, #0
    if (memcmp(at, old, 8) != 0) return;
    na_tune_apply_rest = unity + 0x777da0;
    uint32_t jump[2] = { 0xE51FF004, (uint32_t)(uintptr_t)na_tune_apply_stub };
    kuKernelCpuUnrestrictedMemcpy(at, jump, 8);
    if (memcmp(at, jump, 8) != 0 && ku_compat_emulated()) memcpy(at, jump, 8);
    kuKernelFlushCaches(at, 8);
    l_info("[MAT] counting why materials are applied");
}

static void report_applied(int frames) {
    if (!na_tune_apply_rest) return;
    l_info("[MAT] per 100 frames: %u applied; material %u, shader %u, pass or flags %u, +240 %u, nothing %u", (unsigned)(why[0] * 100 / frames),
           (unsigned)(why[1] * 100 / frames), (unsigned)(why[2] * 100 / frames), (unsigned)(why[3] * 100 / frames),
           (unsigned)(why[4] * 100 / frames), (unsigned)(why[5] * 100 / frames));
    static int dumped = 0;
    for (int i = 0; i < SEEN && seen[i].mat; i++) {
        const uint32_t *w = seen[i].mat, *o = NULL;
        for (int j = 0; j < i && !o; j++)
            if (seen[j].shader == seen[i].shader) o = seen[j].mat;
        char line[400] = "";
        int n = 0;
        if (o && dumped < 3) { // against the first one of the same shader (544 bytes, and what it points to)
            for (int k = 0; k < 136 && n < 200; k++)
                if (w[k] != o[k]) n += snprintf(line + n, sizeof(line) - n, " %d", k * 4);
            const unity_sheet *a = (const unity_sheet *)(w + 16), *b = (const unity_sheet *)(o + 16);
            n += snprintf(line + n, sizeof(line) - n, " | names %d entries %d | values", a->names.size == b->names.size && !memcmp(a->names.data, b->names.data, a->names.size * 4),
                          a->entries.size == b->entries.size && !memcmp(a->entries.data, b->entries.data, a->entries.size * 8));
            if (a->values.size == b->values.size)
                for (uint32_t k = 0; k < a->values.size / 4 && n < 320; k++) {
                    uint32_t x = ((uint32_t *)a->values.data)[k], y = ((uint32_t *)b->values.data)[k];
                    if (x != y) n += snprintf(line + n, sizeof(line) - n, " %u:%x/%x", (unsigned)k * 4, (unsigned)x, (unsigned)y);
                }
        }
        const uint32_t *kw = (const uint32_t *)(uintptr_t)w[12];
        l_info("[MAT]   %p shader %x: %u; keywords %u: %x %x %x %x;%s", w, (unsigned)seen[i].shader, (unsigned)(seen[i].n * 100 / frames),
               (unsigned)w[14], kw ? (unsigned)kw[0] : 0, kw ? (unsigned)kw[1] : 0, kw ? (unsigned)kw[2] : 0, kw ? (unsigned)kw[3] : 0, line);
    }
    dumped += why[0] > 60u * frames;
    memset(seen, 0, sizeof(seen));
    memset(why, 0, sizeof(why));
}

void na_tune_early(void) {
    uintptr_t unity = na_libs[NA_LIB_UNITY].load_addr;
    if (!na_libs[NA_LIB_UNITY].loaded) return;
    keep_pass(unity);
    set_only_values(unity);
    count_applied(unity);
    if (file_exists(DATA_PATH "sin_sprites.txt")) {
        l_info("[TUNE] left out by sin_sprites.txt");
        return;
    }
    static const uint8_t old[6] = { 0xC0, 0xEF, 0x50, 0x00, 0x18, 0xAC };
    uint8_t jump[10] = { 0x00, 0xBF, 0xDF, 0xF8, 0x00, 0xF0 }; // nop; ldr.w pc, [pc]
    uint8_t *at = (uint8_t *)(unity + 0x25254e);
    if (memcmp(at, old, 6) != 0) {
        l_warn("[TUNE] sprites: not the expected code");
        return;
    }
    uintptr_t to = (uintptr_t)na_tune_sprite_stub;
    memcpy(jump + 6, &to, 4);
    na_tune_sprite_rest = unity + 0x25261a + 1;
    __sync_synchronize();
    kuKernelCpuUnrestrictedMemcpy(at, jump, 10);
    if (memcmp(at, jump, 10) != 0 && ku_compat_emulated()) memcpy(at, jump, 10);
    kuKernelFlushCaches(at, 10);
    l_info("[TUNE] sprite properties made once: %s", memcmp(at, jump, 10) == 0 ? "yes" : "the write did not take");
}

static int left_out(const char *file) {
    int r = file_exists(file);
    if (r) l_info("[TUNE] left out by %s", file);
    return r;
}

void na_tune_start(void) {
    uintptr_t unity = na_libs[NA_LIB_UNITY].load_addr;
    uint8_t *(*manager)(int) = (void *)(unity + 0x26f3ec + 1);
    uint8_t *time = manager(7), *physics = manager(14);

    if (!time || *(int64_t *)(time + 72) != STEP_20MS || *(float *)(time + 124) < 49.9f || *(float *)(time + 124) > 50.1f)
        l_warn("[TUNE] time settings not as expected");
    else if (!left_out(DATA_PATH "sin_paso_fisica.txt")) {
        step_rate = (float *)(time + 124);
        step_ticks = (int64_t *)(time + 72);
        FILE *f = fopen(DATA_PATH "paso_fisica.txt", "r"); // test: always this many ms
        if (f) {
            if (fscanf(f, "%d", &forced_ms) != 1 || forced_ms < 10 || forced_ms > 60) forced_ms = 0;
            fclose(f);
        }
        l_info("[TUNE] physics step by frame time%s", forced_ms ? " (forced)" : "");
    }

    // Unity's old "Auto Sync Transforms": every ray cast first updates the colliders of all
    // that moved. Off, they are updated before each physics step (Unity's default since 2018)
    static const uint8_t bools[5] = { 1, 1, 1, 0, 1 }; // from +92 on
    if (!physics || *(int *)(physics + 32) != 8 || *(int *)(physics + 36) != 3 || memcmp(physics + 92, bools, 5) != 0)
        l_warn("[TUNE] physics settings not as expected");
    else if (!left_out(DATA_PATH "sin_sync_fisica.txt")) {
        physics[96] = 0;
        l_info("[TUNE] colliders updated once per physics step");
    }

    static const uint32_t sample_old[2] = { 0xE92D4070, 0xE24DD008 }, events_old[2] = { 0xE92D4010, 0xE24DD008 };
    handle_new = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_new");
    handle_free = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_free");
    if (na_tune_redirect(0x2335f10, sample_old, sample_na, &na_tune_sample_rest)) l_info("[TUNE] SampleAnimation timed");
    if (handle_new && handle_free && !left_out(DATA_PATH "sin_eventos.txt") &&
        na_tune_redirect(0x2337a74, events_old, events_na, &na_tune_events_rest)) l_info("[TUNE] animation events kept");

    static const uint32_t params_old[2] = { 0xE92D4830, 0xE59F4080 }, hole_old[2] = { 0xE92D4FF0, 0xE24DD004 },
                          effect_old[2] = { 0xE24DD00C, 0xE92D4FF0 };
    if (handle_new && handle_free && !left_out(DATA_PATH "sin_parametros.txt") &&
        na_tune_redirect(0x233ec94, params_old, params_na, &na_tune_params_rest)) l_info("[TUNE] animator parameters made once per frame");
    if (!left_out(DATA_PATH "sin_tope_golpes.txt") && na_tune_redirect(0xac3cb0, hole_old, hole_stub, &na_tune_hole_rest) &&
        na_tune_redirect(0xbb61e8, effect_old, effect_stub, &na_tune_effect_rest)) l_info("[TUNE] holes and blood: at most %d ms per frame", HITS_US / 1000);

    na_spawn_start();

    if (na_tune_values_rest) {
        void *(*string_new)(const char *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_string_new");
        int (*property_id)(void *, void *) = (void *)(na_libs[NA_LIB_IL2CPP].load_addr + 0x237c4b0);
        if (string_new && *(uint32_t *)(uintptr_t)property_id == 0xE92D4830) hole_name = property_id(string_new("PositionHole0"), NULL);
        l_info("[TUNE] materials of the pieces: property %x", (unsigned)hole_name);
    }

    na_game_hooks();

    // The two threads that every frame waits for go before the job threads (below the sound)
    if (!left_out(DATA_PATH "sin_prioridad.txt")) {
        int a = sceKernelChangeThreadPriority(na_main_thread, 0x10000100 - 5);
        int b = na_sample_render_tid ? sceKernelChangeThreadPriority(na_sample_render_tid, 0x10000100 - 5) : 0;
        l_info("[TUNE] priority of main 0x%x, render (%x) 0x%x", a, na_sample_render_tid, b);
    }
}

void na_gl_gpu_report(int frames); // na_gles3.c
void na_tune_report(int frames) {
    na_gl_gpu_report(frames);
    l_info("[TUNE] physics step %d ms (%u changes); SampleAnimation %u times, %u us per frame; clip events %u times, %u copies",
           step_ms, (unsigned)steps_changed, (unsigned)sample_n, (unsigned)(sample_us / frames), (unsigned)events_n, (unsigned)events_made);
    l_info("[TUNE] %u sprites per frame with the kept properties", (unsigned)(sprite_n / frames));
    l_info("[TUNE] materials per 100 frames: %u kept, %u applied (other properties)", (unsigned)(pass_kept * 100 / frames),
           (unsigned)(pass_applied * 100 / frames));
    if (na_tune_values_rest)
        l_info("[TUNE] materials alike per 100 frames: %u only their values, %u with the same ones, %u not alike", (unsigned)(values_set * 100 / frames),
               (unsigned)(values_equal * 100 / frames), (unsigned)(values_no * 100 / frames));
    values_set = values_equal = values_no = 0;
    report_applied(frames);
    pass_kept = pass_applied = 0;
    sprite_n = 0;
    if (params_n || hits_n)
        l_info("[TUNE] parameters asked %u times, made %u; holes and blood %u, left out %u",
               (unsigned)params_n, (unsigned)params_made, (unsigned)hits_n, (unsigned)hits_skipped);
    na_spawn_report();
    na_lookup_report();
    na_alloc_report();
    params_n = params_made = hits_n = hits_skipped = 0;
    sample_n = sample_us = events_n = events_made = 0;
}
