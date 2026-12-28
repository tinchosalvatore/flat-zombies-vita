/*
 * Zombies copied while the level loads.
 *
 * Every new zombie is an Object.Instantiate of a prefab with hundreds of parts: 100 to 190 ms on the
 * console in the middle of the fight. Here the copies are made at the end of ManagerZombies.Start, still on
 * the loading screen, from a prefab switched off (so nothing of the copy runs yet). When the game asks for a
 * zombie it gets one of them, placed and switched on: that is when its Awake runs, as in a new one.
 * The game picks each zombie at random from a list. That draw is made when the copy is, with the same
 * odds, and when the time comes the game's own draw is given the number that falls on that zombie. Offsets of Flat Zombies 2.0.8.
 */
#include <stdio.h>
#include "na_modules.h"
#include "na_game.h"
#include "na_threads.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#define MAX_ZONES 8
#define MAX_POOL 32
#define HEAP_KB (258 * 1024)     // main.c
#define KEEP_FREE_KB (28 * 1024) // no more copies with less heap than this (at 40, the console made none after a few levels)
#define REFILL_EVERY 20          // frames between copies made later, with nobody around

int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest);
extern volatile int na_egl_swap_count;
extern int na_main_thread;

typedef struct { // ZombieWithCharacter, inside its array
    void *name;
    float priority, hard_priority;
    void *zombie, *hard;
    void **random; // array: length at +12, items from +16
    void *start;
    float min, max, hard_wall, start_priority;
} kind;

typedef struct { void *klass, *monitor; int length; uint16_t chars[]; } string16;
static struct { void *prefab, *copy, *manager; int kind, hard; uint32_t handle; } pool[MAX_POOL + MAX_ZONES];
static int pooled = 0;
static struct { void *manager; uint32_t handle; int left; } managers[8];
static uint32_t used = 0, missed = 0, made = 0, made_us = 0, on_us = 0, on_max = 0;
static uint32_t dice = 0x2545F491;

static uint32_t (*handle_new)(void *, int);
static void (*handle_free)(uint32_t);
static uint8_t *il2cpp;
static int ready = 0;
#define CALL(offset, ret, ...) ((ret (*)(__VA_ARGS__))(il2cpp + (offset)))
#define ARRAY_LENGTH(a) (*(int *)((uint8_t *)(a) + 12))
#define ARRAY_ITEMS(a) ((void *)((uint8_t *)(a) + 16))

__attribute__((used)) uintptr_t na_spawn_born_rest, na_spawn_pick_rest, na_spawn_start_rest, na_spawn_create_rest, na_spawn_drop_rest, na_spawn_zone_rest;
void *born_real(void *prefab, uint32_t x, uint32_t y, uint32_t z, uint32_t a, uint32_t b, uint32_t c, uint32_t d, void *method);
void *pick_real(kind *k, void *method);
void start_real(void *manager, void *method);
void create_real(void *manager, void *method);
void *drop_real(void *prefab, void *parent, int max, void *method);
void zone_real(void *zone, int index, uint32_t total, uint32_t scale, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type born_real, %function\nborn_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #20\n"
        " ldr r12, =na_spawn_born_rest\n ldr pc, [r12]\n"
        ".type pick_real, %function\npick_real: push {r4, r5, r11, lr}\n ldr r5, [r0, #20]\n ldr r12, =na_spawn_pick_rest\n ldr pc, [r12]\n"
        ".type start_real, %function\nstart_real: push {r4, r5, r6, lr}\n vpush {d8-d9}\n ldr r12, =na_spawn_start_rest\n ldr pc, [r12]\n"
        ".type create_real, %function\ncreate_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #4\n ldr r12, =na_spawn_create_rest\n ldr pc, [r12]\n"
        ".type drop_real, %function\ndrop_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #12\n ldr r12, =na_spawn_drop_rest\n ldr pc, [r12]\n"
        ".type zone_real, %function\nzone_real: push {r4, r5, r6, r7, r8, lr}\n vpush {d8-d13}\n ldr r12, =na_spawn_zone_rest\n ldr pc, [r12]\n.ltorg\n");

static void set_active(void *component, int on) {
    void *object = CALL(0x23b8094, void *, void *, void *)(component, NULL);
    if (object) CALL(0x23bdad8, void, void *, int, void *)(object, on, NULL);
}

static int is_active(void *component) {
    void *object = CALL(0x23b8094, void *, void *, void *)(component, NULL);
    return object && (CALL(0x23bdbd4, int, void *, void *)(object, NULL) & 0xFF);
}

static void forget(int i) {
    handle_free(pool[i].handle);
    pool[i] = pool[--pooled];
}

// What a level that ended left here (its objects went with the scene)
static void clean(void) {
    for (int i = pooled - 1; i >= 0; i--)
        if (!na_game_alive(pool[i].copy) || !na_game_alive(pool[i].prefab)) forget(i);
    for (int i = 0; i < 8; i++) {
        if (!managers[i].manager || na_game_alive(managers[i].manager)) continue;
        handle_free(managers[i].handle);
        managers[i].manager = NULL;
    }
}

// How much of each kind is left to draw. Unless randomEntity (0x2c) is on, the game draws like cards from a
// deck: the priority is how many there are and goes down with each one, so the copies already made count
static float left_of(void *manager, const kind *k, int i, int hard) {
    if (hard && !na_game_alive(k->hard)) return 0;
    float n = hard ? k->hard_priority : k->priority;
    if (!*((uint8_t *)manager + 0x2c))
        for (int j = 0; j < pooled; j++) n -= pool[j].manager == manager && pool[j].kind == i && pool[j].hard == hard;
    return n > 0 ? n : 0;
}
static float weight(void *manager, const kind *k, int i) { return left_of(manager, k, i, 0) + left_of(manager, k, i, 1); }

// One of the manager's prefabs, with the odds of ManagerZombies.CreateEntity
static void *choose(void *manager, int *which, int *hard) {
    void *zombies = *(void **)((uint8_t *)manager + 0x30);
    if (!zombies || ARRAY_LENGTH(zombies) < 1) return NULL;
    kind *k = ARRAY_ITEMS(zombies);
    int n = ARRAY_LENGTH(zombies);
    float total = 0;
    for (int i = 0; i < n; i++) total += weight(manager, &k[i], i);
    if (total <= 0) return NULL;
    dice = dice * 1664525 + 1013904223;
    float at = total * ((dice >> 8) & 0xFFFF) / 65536.0f;
    int i = 0;
    for (; i < n - 1 && at >= weight(manager, &k[i], i); i++) at -= weight(manager, &k[i], i);
    *which = i;
    // Its harder version, as often as the manager says now
    float scale = *(float *)((uint8_t *)manager + 0x5c), w = weight(manager, &k[i], i);
    if (scale > 1.0f) scale = 1.0f;
    *hard = scale > 0 && na_game_alive(k[i].hard) && at <= w * scale;
    if (*hard) return k[i].hard;
    if (left_of(manager, &k[i], i, 0) <= 0) return NULL; // only the harder one is left
    dice = dice * 1664525 + 1013904223;
    if (k[i].random && ARRAY_LENGTH(k[i].random) > 0)
        return na_game_alive(((void **)ARRAY_ITEMS(k[i].random))[(dice >> 8) % ARRAY_LENGTH(k[i].random)]);
    return na_game_alive(k[i].zombie);
}

static int pool_max = MAX_POOL; // test: copias.txt has another number

static int copies_of(int zones) {
    int n = 0;
    for (int i = 0; i < pooled; i++) n += !pool[i].manager == zones;
    return n;
}

static int copy_of(void *prefab, void *manager, int which, int hard) {
    if (pooled >= MAX_POOL + MAX_ZONES || HEAP_KB - (int)((unsigned)mallinfo().uordblks / 1024) < KEEP_FREE_KB) return 0;
    if (!na_game_alive(prefab) || !is_active(prefab)) return 0;
    uint64_t t = sceKernelGetProcessTimeWide();
    set_active(prefab, 0);
    // Far away, in case something draws it: it is placed when it is used
    void *copy = CALL(0x23c68c4, void *, void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void *)
    (prefab, 0, 0xC3FA0000 /* -500.0f */, 0, 0, 0, 0, 0x3F800000 /* 1.0f */, NULL);
    set_active(prefab, 1);
    made_us += (uint32_t)(sceKernelGetProcessTimeWide() - t);
    if (!na_game_alive(copy)) return 0;
    made++;
    pool[pooled].prefab = prefab;
    pool[pooled].copy = copy;
    pool[pooled].manager = manager;
    pool[pooled].kind = which;
    pool[pooled].hard = hard;
    pool[pooled++].handle = handle_new(copy, 0);
    return 1;
}

static int make_one(void *manager) {
    if (copies_of(0) >= pool_max) return 0;
    int which = 0, hard = 0;
    void *prefab = choose(manager, &which, &hard);
    return copy_of(prefab, manager, which, hard);
}

/* TriggerZombie: a place that brings its zombie when the player steps on it. Which one is decided while loading,
 * in UpdateZombieByTriggerIndex; its copy is made there, for the first MAX_ZONES, and for the rest on the way */
static struct { void *zone; uint32_t handle; int done; } zones[128];
static int zone_count;
static int zone_copy(int i) {
    void *prefab = *(void **)((uint8_t *)zones[i].zone + 0x20);
    if (!na_game_alive(prefab)) return 0;
    zones[i].done = 1;
    return copy_of(prefab, NULL, 0, 0);
}
static void zone_na(void *zone, int index, uint32_t total, uint32_t scale, void *method) {
    zone_real(zone, index, total, scale, method);
    if (!zone || sceKernelGetThreadId() != na_main_thread) return;
    for (int i = zone_count - 1; i >= 0; i--) {
        if (na_game_alive(zones[i].zone) && zones[i].zone != zone) continue;
        handle_free(zones[i].handle);
        zones[i] = zones[--zone_count];
    }
    if (zone_count == (int)(sizeof(zones) / sizeof(zones[0]))) return;
    zones[zone_count].zone = zone;
    zones[zone_count].done = 0;
    zones[zone_count++].handle = handle_new(zone, 0);
    clean();
    int ok = copies_of(1) < (pool_max < MAX_ZONES ? pool_max : MAX_ZONES) && zone_copy(zone_count - 1);
    if (!ok || zone_count == 1) l_info("[SPAWN] zone %d (index %d): zombie %p, %s", zone_count, index, *(void **)((uint8_t *)zone + 0x20), ok ? "copied" : "later");
}

static void start_na(void *manager, void *method) {
    start_real(manager, method);
    if (!manager || sceKernelGetThreadId() != na_main_thread) return;
    clean();
    int total = *(int *)((uint8_t *)manager + 0x28), i = 0;
    while (i < 8 && managers[i].manager) i++;
    if (i == 8 || total < 1) return;
    uint64_t t = sceKernelGetProcessTimeWide();
    int n = 0;
    for (int j = 0; j < total && j < MAX_POOL; j++) n += make_one(manager);
    managers[i].manager = manager;
    managers[i].handle = handle_new(manager, 0);
    managers[i].left = total - n;
    l_info("[SPAWN] %d of %d zombies copied while loading: %u ms, heap %u KB used", n, total,
           (unsigned)(sceKernelGetProcessTimeWide() - t) / 1000, (unsigned)mallinfo().uordblks / 1024);
}

// ManagerZombies.CreateEntity: the copy it is going to get, and whether its draw is still to come
static int want = -1, draw = 0, creating = 0;
static void create_na(void *manager, void *method) {
    want = -1;
    if (sceKernelGetThreadId() == na_main_thread)
        for (int i = 0; i < pooled && want < 0; i++)
            if (pool[i].manager == manager && na_game_alive(pool[i].copy)) want = i;
    draw = want >= 0;
    creating = 1;
    create_real(manager, method);
    want = -1;
    draw = creating = 0;
}

// UnityEngine.Random.value, from 0 to 1. The one of CreateEntity is multiplied by the sum of the odds
static uint32_t (*random_real)(void);
static uint32_t random_na(void) {
    uint32_t r = random_real(); // always drawn: the ones after it stay as they were
    if (!draw || sceKernelGetThreadId() != na_main_thread) return r;
    draw = 0;
    uint8_t *m = pool[want].manager;
    void *zombies = *(void **)(m + 0x30);
    float total = *(float *)(m + 0x70);
    if (!zombies || pool[want].kind >= ARRAY_LENGTH(zombies) || total <= 0) return r;
    const kind *k = (kind *)ARRAY_ITEMS(zombies) + pool[want].kind;
    float scale = *(float *)(m + 0x5c), from = k->min, to = k->max;
    if (scale > 0 && na_game_alive(k->hard)) {
        if (pool[want].hard) to = k->hard_wall;
        else from = k->hard_wall;
    } else if (pool[want].hard) return r;
    if (to <= from) return r;
    union { float f; uint32_t u; } v = { .f = (from + to) * 0.5f / total };
    return v.u;
}

static void *pick_na(kind *k, void *method) {
    if (want >= 0 && !draw && sceKernelGetThreadId() == na_main_thread && !pool[want].hard) {
        void *prefab = pool[want].prefab;
        if (k->zombie == prefab) return prefab;
        for (int j = 0; k->random && j < ARRAY_LENGTH(k->random); j++)
            if (((void **)ARRAY_ITEMS(k->random))[j] == prefab) return prefab;
    }
    return pick_real(k, method);
}

static void *born_na(void *prefab, uint32_t x, uint32_t y, uint32_t z, uint32_t a, uint32_t b, uint32_t c, uint32_t d, void *method) {
    if (sceKernelGetThreadId() != na_main_thread) return born_real(prefab, x, y, z, a, b, c, d, method);
    uint64_t t = sceKernelGetProcessTimeWide();
    for (int j = want >= 0 ? -1 : 0; j < pooled; j++) {
        int i = j < 0 ? want : j;
        if (pool[i].prefab != prefab || !na_game_alive(pool[i].copy)) continue;
        void *copy = pool[i].copy, *transform = CALL(0x23b7ebc, void *, void *, void *)(copy, NULL);
        CALL(0x23d1808, void, void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void *)
        (transform, x, y, z, a, b, c, d, NULL);
        set_active(copy, 1);
        // the oldest first: the ones left keep their order
        handle_free(pool[i].handle);
        for (pooled--; i < pooled; i++) pool[i] = pool[i + 1];
        uint32_t us = (uint32_t)(sceKernelGetProcessTimeWide() - t);
        used++;
        on_us += us;
        if (us > on_max) on_max = us;
        return copy;
    }
    void *copy = born_real(prefab, x, y, z, a, b, c, d, method);
    if (sceKernelGetProcessTimeWide() - t > 5000) {
        missed++;
        static int told = 0;
        if (told++ < 60) {
            if (want >= 0) l_info("[SPAWN] none ready of %p: expected %p (kind %d, hard %d), draw %s", prefab, pool[want].prefab,
                                  pool[want].kind, pool[want].hard, draw ? "not made" : "made");
            else {
                string16 *name = CALL(0x23c6548, void *, void *, void *)(prefab, NULL);
                char text[48];
                int n = 0;
                for (; name && n < name->length && n < 47; n++) text[n] = (char)name->chars[n];
                text[n] = 0;
                l_info("[SPAWN] none ready of %p, %s: %s, %u us", prefab, text, creating ? "no copies left" : "asked by something else",
                       (unsigned)(sceKernelGetProcessTimeWide() - t));
            }
        }
    }
    return copy;
}

// From Player.Update: more copies for long levels, one at a time
static int drops_now, drops_at;
static uint32_t refilled;
static uint32_t drops_asked, drops_made, drops_off, drops_turn;

void na_spawn_frame(void) {
    static int last = 0;
    if (!ready || sceKernelGetThreadId() != na_main_thread || na_egl_swap_count - last < REFILL_EVERY) return;
    last = na_egl_swap_count;
    int few = copies_of(0) <= (pool_max < 16 ? pool_max : 16) / 2, next = -1;
    if (copies_of(1) <= (pool_max < MAX_ZONES ? pool_max : MAX_ZONES) / 2)
        for (int i = 0; i < zone_count && next < 0; i++)
            if (!zones[i].done && na_game_alive(zones[i].zone)) next = i;
    if (!few && next < 0) return;
    // With zombies around only when they are running out: making one takes longer than bringing it
    if (copies_of(next >= 0 && !(few && copies_of(0) < copies_of(1))) > 2 && CALL(0xabafb0, int, void *)(NULL) > 0) return; // ZombieInHome.numAlive
    if (next >= 0 && !(few && copies_of(0) < copies_of(1))) {
        zone_copy(next);
        zones[next].done = 1;
        refilled++;
        return;
    }
    int best = -1, least = 0;
    for (int i = 0; i < 8; i++) { // the one with the fewest copies
        void *m = managers[i].manager;
        if (!m || !na_game_alive(m) || managers[i].left < 1) continue;
        int n = 0;
        for (int j = 0; j < pooled; j++) n += pool[j].manager == m;
        if (best < 0 || n < least) { best = i; least = n; }
    }
    if (best >= 0 && make_one(managers[best].manager)) { managers[best].left--; refilled++; }
}

void na_spawn_report(void) {
    if (drops_asked) l_info("[SPAWN] blood drops: %u asked, %u made, %u that were off, %u in turn", (unsigned)drops_asked, (unsigned)drops_made,
                            (unsigned)drops_off, (unsigned)drops_turn);
    drops_asked = drops_made = drops_off = drops_turn = 0;
    if (refilled) l_info("[SPAWN] %u copies made on the way", (unsigned)refilled);
    refilled = 0;
    if (!used && !missed && !made) return;
    l_info("[SPAWN] made before %u (%u us each), used %u (%u us each, %u at most), made in the fight %u, ready %d", (unsigned)made,
           made ? (unsigned)(made_us / made) : 0, (unsigned)used, used ? (unsigned)(on_us / used) : 0, (unsigned)on_max, (unsigned)missed, pooled);
    made = made_us = used = on_us = on_max = missed = 0;
}

/* BloodBase.GetCopy(prefab, parent, max): the game makes a new drop until there are `max` of a kind, even with
 * drops that are off and could be used again, and a shot asks for several at once. It gets a lower maximum: a
 * drop that is off is used first, and when there is none only DROPS_FRAME are made per frame (past DROPS_MIN of
 * that kind). At the maximum the game does what it always did: one that is off, or else the next in turn. */
#define DROPS_FRAME 1
#define DROPS_MIN 4
static void *drop_na(void *prefab, void *parent, int max, void *method) {
    uintptr_t il = na_libs[NA_LIB_IL2CPP].load_addr;
    uint8_t *known = (uint8_t *)(il + 0xb4adb0 + *(int32_t *)(il + 0xb4b2a8)); // its classes are loaded
    if (!prefab || max < 2 || !*known || (uintptr_t)__builtin_return_address(0) == il + 0xbb5dc8 /* made while loading */ || sceKernelGetThreadId() != na_main_thread) return drop_real(prefab, parent, max, method);
    uint8_t *klass = **(uint8_t ***)(il + 0xb4ae78 + *(int32_t *)(il + 0xb4b2d4));
    if (!*(int *)(klass + 116)) return drop_real(prefab, parent, max, method);
    uint8_t *list = **(uint8_t ***)(klass + 92);
    void *items = list ? *(void **)(list + 8) : NULL;
    if (!items) return drop_real(prefab, parent, max, method);
    int n = 0, off = 0, size = *(int *)(list + 12);
    for (int i = 0; i < size && n < max; i++) {
        uint8_t *drop = ((void **)ARRAY_ITEMS(items))[i];
        if (!drop || *(void **)(drop + 0x10) != prefab) continue;
        n++;
        if (!off && na_game_alive(drop)) {
            void *object = CALL(0x23b8094, void *, void *, void *)(drop, NULL);
            off = object && !(CALL(0x23bdcc0, int, void *, void *)(object, NULL) & 0xFF);
        }
    }
    drops_asked++;
    if (drops_at != na_egl_swap_count) { drops_at = na_egl_swap_count; drops_now = 0; }
    if (n < max) {
        if (off) { max = n; drops_off++; }
        else if (n >= DROPS_MIN && drops_now >= DROPS_FRAME) { max = n; drops_turn++; }
        else { drops_now++; drops_made++; }
    }
    return drop_real(prefab, parent, max, method);
}

void na_spawn_start(void) {
    il2cpp = (uint8_t *)na_libs[NA_LIB_IL2CPP].load_addr;
    static const uint32_t drop_old[2] = { 0xE92D4FF0, 0xE24DD00C };
    if (file_exists(DATA_PATH "sin_gotas.txt")) l_info("[SPAWN] blood drops as the game does, by sin_gotas.txt");
    else l_info("[SPAWN] blood drops used again before making more: %s", na_tune_redirect(0xb4ad90, drop_old, drop_na, &na_spawn_drop_rest) ? "yes" : "no");
    if (file_exists(DATA_PATH "sin_copias.txt")) {
        l_info("[SPAWN] left out by sin_copias.txt");
        return;
    }
    handle_new = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_new");
    handle_free = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_free");
    static const uint32_t born_old[2] = { 0xE92D4FF0, 0xE24DD014 }, pick_old[2] = { 0xE92D4830, 0xE5905014 },
                          start_old[2] = { 0xE92D4070, 0xED2D8B04 };
    ready = handle_new && handle_free && na_tune_redirect(0xde394c, born_old, born_na, &na_spawn_born_rest) &&
            na_tune_redirect(0xa8e508, pick_old, pick_na, &na_spawn_pick_rest) &&
            na_tune_redirect(0xc1af60, start_old, start_na, &na_spawn_start_rest);
    static const uint32_t zone_old[2] = { 0xE92D41F0, 0xED2D8B0C };
    int by_zone = ready && na_tune_redirect(0xab2d78, zone_old, zone_na, &na_spawn_zone_rest);
    FILE *f = fopen(DATA_PATH "copias.txt", "r");
    if (f) {
        if (fscanf(f, "%d", &pool_max) != 1 || pool_max < 1 || pool_max > MAX_POOL) pool_max = MAX_POOL;
        fclose(f);
    }
    // Random.value goes through a pointer that it keeps once it is found
    static const uint32_t create_old[2] = { 0xE92D4FF0, 0xE24DD004 };
    if (ready && *(uint32_t *)(il2cpp + 0x23b34a4) == 0xE59F0030) {
        CALL(0x23b34a4, uint32_t, void *)(NULL);
        void **kept = (void **)(il2cpp + 0x23b34b0 + *(int32_t *)(il2cpp + 0x23b34dc));
        if (*kept && na_tune_redirect(0xc1b1f4, create_old, create_na, &na_spawn_create_rest)) {
            random_real = *kept;
            __sync_synchronize();
            *kept = random_na;
        }
    }
    l_info("[SPAWN] zombies copied while loading: %s, draw %s, zones %s, up to %d", ready ? "yes" : "no", random_real ? "yes" : "no", by_zone ? "yes" : "no", pool_max);
}
