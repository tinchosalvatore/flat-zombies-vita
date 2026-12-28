/*
 * The game's list of damaged sprites, searched natively.
 *
 * Every hit asks several times for a sprite in a static array of hundreds of entries (SceneZombieManager), and the
 * game goes through all of it with Unity's == and, in the longest one, one list inside another comparing
 * strings: half of the time of a slow shot (100 to 220 ms on the console) and of a slow dismemberment. Here the
 * same searches run over a compact copy of the array, with the same answers. Entries are only written by their constructor, and the
 * copy is compared with the array on every use.
 * Also here, two things that made most of the garbage, and with it the pauses of the collector: the events of
 * AnimatorRangeClip and ScenePlayerInfo.SpaceRemove. Offsets of Flat Zombies 2.0.8.
 */
#include "na_gcpark.h"
#include "na_modules.h"
#include "na_threads.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdlib.h>
#include <string.h>

int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest);
extern int na_main_thread;

typedef struct { void *klass, *monitor; void *source, *sprite; void *ids; } entry; // SystemDrawVector
typedef struct { void *klass, *monitor, *bounds; int length; void *items[]; } array;
typedef struct { void *klass, *monitor; int length; uint16_t chars[]; } string;

#define MAX_ENTRIES 8192
static entry *items[MAX_ENTRIES];
static void *sprites[MAX_ENTRIES], *sources[MAX_ENTRIES];
static int count = 0;
static uint8_t *il2cpp;
static uint32_t asked = 0, by_game = 0, built = 0;
static int check = 0; // test: comparar.txt runs the game's search too
static uint32_t differ = 0;

__attribute__((used)) uintptr_t na_lookup_has_rest, na_lookup_source_rest, na_lookup_made_rest, na_lookup_find_rest, na_lookup_space_rest;
int has_real(void *sprite, string *id, void *method);
void *source_real(void *sprite, void *method);
void *made_real(void *sprite, string *id, void *method);
entry *find_real(void *sprite, void *method);
void *space_real(string *s, int key, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type has_real, %function\nhas_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #12\n ldr r12, =na_lookup_has_rest\n ldr pc, [r12]\n"
        ".type made_real, %function\nmade_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #12\n ldr r12, =na_lookup_made_rest\n ldr pc, [r12]\n"
        ".type source_real, %function\nsource_real: push {r4, r5, r6, r7, r8, r9, r11, lr}\n ldr r12, =na_lookup_source_rest\n ldr r12, [r12]\n ldr r4, [r12, #0x160]\n bx r12\n"
        ".type find_real, %function\nfind_real: push {r4, r5, r6, r7, r8, r9, r11, lr}\n ldr r12, =na_lookup_find_rest\n ldr r12, [r12]\n ldr r4, [r12, #0x154]\n bx r12\n"
        ".type space_real, %function\nspace_real: push {r4, r5, r6, r7, r8, r9, r11, lr}\n sub sp, sp, #8\n ldr r12, =na_lookup_space_rest\n ldr pc, [r12]\n.ltorg\n");

// The copy, brought up to date. 0: the game has to do it (class not ready, an empty entry, too many)
static int refresh(void) {
    if (sceKernelGetThreadId() != na_main_thread) return 0;
    if (!il2cpp[0xb5d14c + *(int32_t *)(il2cpp + 0xb5d400)]) return 0; // that method has not found its classes yet
    uint8_t *klass = **(uint8_t ***)(il2cpp + 0xb5d184 + *(int32_t *)(il2cpp + 0xb5d40c));
    if (!klass || ((uintptr_t)klass & 3) || !*(int *)(klass + 116)) return 0;
    array *list = *(array **)(*(uint8_t **)(klass + 92) + 4);
    if (!list || list->length > MAX_ENTRIES) return 0;
    int n = list->length;
    if (n != count || memcmp(list->items, items, n * sizeof(void *)) != 0) {
        int from = 0, both = n < count ? n : count;
        while (from < both && list->items[from] == items[from]) from++;
        count = from;
        for (int i = from; i < n; i++) {
            entry *e = list->items[i];
            if (!e || !e->ids) return 0;
            items[i] = e;
            sprites[i] = e->sprite;
            sources[i] = e->source;
            count = i + 1;
        }
        built++;
    }
    return 1;
}

static int index_of(void *const *in, const void *what, int from) {
    for (int i = from; i < count; i++)
        if (in[i] == what) return i;
    return -1;
}

static int same(const string *a, const string *b) {
    return a == b || (a && b && a->length == b->length && memcmp(a->chars, b->chars, a->length * 2) == 0);
}

static int among(const array *ids, const string *id) {
    for (int i = 0; i < ids->length; i++)
        if (same(ids->items[i], id)) return 1;
    return 0;
}

// SystemDrawVector.OnReadServer with a list: e holds just the ids of `ids` and `id`
static int holds_all(const entry *e, const array *ids, const string *id) {
    const array *mine = e->ids;
    if (!among(mine, id)) return 0;
    for (int i = 0; i < ids->length; i++)
        if (!among(mine, ids->items[i])) return 0;
    for (int i = 0; i < mine->length; i++)
        if (!same(mine->items[i], id) && !among(ids, mine->items[i])) return 0;
    return 1;
}

static int holds_one(const entry *e, const string *id) {
    const array *mine = e->ids;
    return mine->length == 1 && same(mine->items[0], id);
}

static int alive(const void *object) { return object && *(void **)((uint8_t *)object + 8); }

static void compared(const char *what, int equal) {
    if (!equal && differ++ < 20) l_warn("[LOOKUP] %s: another answer than the game's", what);
}

// The entry made from `sprite` by adding `id`; -1: there is none, -2: something destroyed, the game has to say.
// The game's loop, step by step. `both`: a known sprite that is not found with that id also goes through the second test
static int added(void *sprite, const string *id, int both) {
    for (int i = 0; i < count; i++) {
        if (sprites[i] == sprite) {
            const entry *e = items[i];
            if (!alive(e->source)) return -2;
            for (int j = index_of(sources, e->source, 0); j >= 0; j = index_of(sources, e->source, j + 1))
                if (holds_all(items[j], e->ids, id)) return j;
            if (!both) continue;
        }
        if (sources[i] == sprite && holds_one(items[i], id)) return i;
    }
    return -1;
}

// SceneZombieManager.OnSetReadDebug(sprite, id): is there one?
static int has_na(void *sprite, string *id, void *method) {
    asked++;
    if (!alive(sprite) || !id || !refresh()) { by_game++; return has_real(sprite, id, method); }
    int r = added(sprite, id, 0);
    if (r == -2) { by_game++; return has_real(sprite, id, method); }
    r = r >= 0;
    if (check) compared("has", r == (has_real(sprite, id, method) & 0xFF));
    return r;
}

// SceneZombieManager.GetStartEventClick(sprite, id): the sprite with that damage, or the same one
static void *made_na(void *sprite, string *id, void *method) {
    asked++;
    if (!alive(sprite) || !id || !refresh()) { by_game++; return made_real(sprite, id, method); }
    int j = added(sprite, id, 1);
    void *r = j >= 0 ? items[j]->sprite : NULL;
    for (int i = index_of(sprites, sprite, 0); j == -1 && i >= 0; i = index_of(sprites, sprite, i + 1)) {
        if (((array *)items[i]->ids)->length != 1) continue;
        void *source = items[i]->source;
        if (!alive(source)) { j = -2; break; }
        for (int k = index_of(sources, source, 0); k >= 0 && j == -1; k = index_of(sources, source, k + 1))
            if (holds_one(items[k], id)) r = items[j = k]->sprite;
    }
    if (j == -2) { by_game++; return made_real(sprite, id, method); }
    if (j == -1) r = sprite;
    if (check) compared("made", r == made_real(sprite, id, method));
    return r;
}

// SceneZombieManager.AddGizmosServer(sprite): the sprite it was made from, or the same one
static void *source_na(void *sprite, void *method) {
    asked++;
    if (!alive(sprite) || !refresh()) { by_game++; return source_real(sprite, method); }
    int i = index_of(sprites, sprite, 0);
    void *r = i >= 0 ? sources[i] : sprite;
    if (check) compared("source", r == source_real(sprite, method));
    return r;
}

// SceneZombieManager.RemoveEventCamera(sprite): its entry
static entry *find_na(void *sprite, void *method) {
    asked++;
    if (!alive(sprite) || !refresh()) { by_game++; return find_real(sprite, method); }
    int i = index_of(sprites, sprite, 0);
    entry *r = i >= 0 ? items[i] : NULL;
    if (check) compared("find", r == find_real(sprite, method));
    return r;
}

// ScenePlayerInfo.SpaceRemove(text, key): every character xor the key
static void *(*string_new)(const uint16_t *, int);
static uint32_t coded = 0;
static void *space_na(string *s, int key, void *method) {
    uint16_t few[256], *to = few;
    if (!s || s->length < 1 || (s->length > 256 && !(to = malloc(s->length * 2)))) return space_real(s, key, method);
    for (int i = 0; i < s->length; i++) to[i] = s->chars[i] ^ (uint16_t)key;
    void *r = string_new(to, s->length);
    if (to != few) free(to);
    coded++;
    return r;
}

/*
 * AnimatorRangeClip.OnSetDisableGameOver(events, time, targets): the events of a weapon's reload. On every frame, for each of some 80
 * events, the game made an object and a delegate to look for it in the list of those already launched: three quarters of the garbage of a
 * fight. An event matters only when it has to be launched (within EVENT_S after its time, not in the list) or taken off the list (in it,
 * past that time). The game gets just those.
 */
#define EVENT_S 0.08f
typedef struct { void *klass, *monitor; float time; string *function; } animation_event;
__attribute__((used)) uintptr_t na_lookup_events_rest;
void events_real(array *events, uint32_t time, array *targets, void *method);
__asm__(".text\n.arm\n.align 2\n.type events_real, %function\nevents_real: push {r4, r5, r6, r7, r8, r9, r10, r11, lr}\n sub sp, sp, #4\n"
        " ldr r12, =na_lookup_events_rest\n ldr pc, [r12]\n.ltorg\n");
static uint32_t events_seen = 0, events_passed = 0;

static void events_na(array *events, uint32_t time, array *targets, void *method) {
    union { uint32_t u; float f; } now = { .u = time };
    uint8_t *klass = NULL;
    if (events && il2cpp[0xa5f24c + *(int32_t *)(il2cpp + 0xa5f884)]) klass = **(uint8_t ***)(il2cpp + 0xa5f474 + *(int32_t *)(il2cpp + 0xa5f8bc));
    struct { void *klass, *monitor; array *items; int size; } *launched = klass && !((uintptr_t)klass & 3) && *(int *)(klass + 116) ? **(void ***)(klass + 92) : NULL;
    if (!launched || !launched->items) { events_real(events, time, targets, method); return; }
    int n = 0;
    array *some = NULL;
    for (int pass = 0; pass < 2; pass++) {
        int k = 0;
        for (int i = 0; i < events->length; i++) {
            animation_event *e = events->items[i];
            if (!e) { events_real(events, time, targets, method); return; }
            int known = 0, on = !(e->time > now.f) && now.f - e->time <= EVENT_S;
            for (int j = 0; j < launched->size && !known; j++) {
                const animation_event *l = launched->items->items[j];
                known = l && l->time == e->time && same(l->function, e->function);
            }
            if (on == known) continue;
            if (some && k < n) some->items[k] = e;
            k++;
        }
        if (some) break;
        n = k;
        events_seen += events->length;
        if (!n) return;
        events_passed += n;
        some = ((array *(*)(void *, int))(il2cpp + 0x98f058))(events->klass, n);
        if (!some) { events_real(events, time, targets, method); return; }
    }
    events_real(some, time, targets, method);
}

/*
 * ScenePlayerInfo.SaveByInterval(seconds): Player.set_damageTotal saves the game with it when the player is hit, some 50 ms on the
 * console in the middle of the fight. While there are zombies it is left for later: for when none is left, or SAVE_LATE_S after. The
 * other ways to save (death, end of the level, menus) are the game's own and write everything there is.
 */
#define SAVE_LATE_S 30
__attribute__((used)) uintptr_t na_lookup_interval_rest;
void interval_real(uint32_t seconds, void *method);
__asm__(".text\n.arm\n.align 2\n.type interval_real, %function\ninterval_real: push {r4, r5, r11, lr}\n vpush {d8-d9}\n"
        " ldr r12, =na_lookup_interval_rest\n ldr pc, [r12]\n.ltorg\n");
static uint64_t save_wanted = 0, save_late_us = SAVE_LATE_S * 1000000ull;
static uint32_t saves_asked = 0, saves_done = 0;

static int zombies_alive(void) { return ((int (*)(void *))(il2cpp + 0xabafb0))(NULL); } // ZombieInHome.numAlive

static void interval_na(uint32_t seconds, void *method) {
    saves_asked++;
    if (!seconds /* 0.0: died, or starts over */ || sceKernelGetThreadId() != na_main_thread || zombies_alive() < 1) {
        save_wanted = 0;
        interval_real(seconds, method);
        return;
    }
    if (!save_wanted) save_wanted = sceKernelGetProcessTimeWide();
}

static int alive_now = 0;
static uint32_t updated_frames = 0, quiet_frames = 0;

// From Player.Update
void na_lookup_frame(void) {
    static int wait = 0, quiet = 0;
    if (++wait < 30) return;
    wait = 0;
    int alive = zombies_alive();
    quiet = alive > 0 ? 0 : quiet + 1;
    alive_now = alive;
    updated_frames++;
    quiet_frames += alive < 1;
    if (quiet >= 2) na_gc_calm();
    if (!save_wanted) return;
    if (alive > 0 && sceKernelGetProcessTimeWide() - save_wanted < save_late_us) return;
    save_wanted = 0;
    saves_done++;
    uint64_t t = sceKernelGetProcessTimeWide();
    interval_real(0, NULL);
    l_info("[LOOKUP] saved now, with %d zombies near: %u us", alive, (unsigned)(sceKernelGetProcessTimeWide() - t));
}

void na_lookup_report(void) {
    if (updated_frames) l_info("[LOOKUP] zombies near: %d now; none in %u of %u looks", alive_now, (unsigned)quiet_frames, (unsigned)updated_frames);
    updated_frames = quiet_frames = 0;
    if (saves_asked) l_info("[LOOKUP] saves asked by hits %u, left for later and done %u", (unsigned)saves_asked, (unsigned)saves_done);
    saves_asked = saves_done = 0;
    if (events_seen) l_info("[LOOKUP] animation events: %u looked at, %u for the game", (unsigned)events_seen, (unsigned)events_passed);
    events_seen = events_passed = 0;
    if (asked) l_info("[LOOKUP] sprites asked %u times, by the game %u, %d in the list, %u changes; differ %u", (unsigned)asked, (unsigned)by_game,
                      count, (unsigned)built, (unsigned)differ);
    if (coded) l_info("[LOOKUP] %u strings coded in one go", (unsigned)coded);
    asked = by_game = built = coded = 0;
}

void na_lookup_start(void) {
    il2cpp = (uint8_t *)na_libs[NA_LIB_IL2CPP].load_addr;
    static const uint32_t big[2] = { 0xE92D4FF0, 0xE24DD00C }, source_old[2] = { 0xE92D4BF0, 0xE59F415C }, find_old[2] = { 0xE92D4BF0, 0xE59F4150 },
                          space_old[2] = { 0xE92D4BF0, 0xE24DD008 };
    check = file_exists(DATA_PATH "comparar.txt");
    if (file_exists(DATA_PATH "sin_busqueda.txt")) l_info("[LOOKUP] sprites left to the game by sin_busqueda.txt");
    else {
        // All four read the same array
        uintptr_t list = *(uintptr_t *)(il2cpp + 0xb5d184 + *(int32_t *)(il2cpp + 0xb5d40c));
        int ok = list == *(uintptr_t *)(il2cpp + 0xb736d0 + *(int32_t *)(il2cpp + 0xb737f8)) &&
                 list == *(uintptr_t *)(il2cpp + 0xb730ec + *(int32_t *)(il2cpp + 0xb73678)) &&
                 list == *(uintptr_t *)(il2cpp + 0xb5e568 + *(int32_t *)(il2cpp + 0xb5e684));
        ok = ok && na_tune_redirect(0xb5d130, big, has_na, &na_lookup_has_rest) && na_tune_redirect(0xb73098, big, made_na, &na_lookup_made_rest) &&
             na_tune_redirect(0xb73684, source_old, source_na, &na_lookup_source_rest) && na_tune_redirect(0xb5e51c, find_old, find_na, &na_lookup_find_rest);
        l_info("[LOOKUP] damaged sprites searched natively: %s%s", ok ? "yes" : "no", check ? ", compared with the game's" : "");
    }
    static const uint32_t events_old[2] = { 0xE92D4FF0, 0xE24DD004 };
    if (file_exists(DATA_PATH "sin_filtro_eventos.txt")) l_info("[LOOKUP] animation events as the game does, by sin_filtro_eventos.txt");
    else l_info("[LOOKUP] animation events, only those that matter: %s", na_tune_redirect(0xa5f224, events_old, events_na, &na_lookup_events_rest) ? "yes" : "no");
    string_new = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_string_new_utf16");
    if (file_exists(DATA_PATH "sin_guardado.txt")) l_info("[LOOKUP] saving as the game does, by sin_guardado.txt");
    else {
        if (file_exists(DATA_PATH "gc_calma_ya.txt")) save_late_us = 2000000; // test
        static const uint32_t interval_old[2] = { 0xE92D4830, 0xED2D8B04 };
        l_info("[LOOKUP] saves left for when no zombie is near: %s", na_tune_redirect(0xb6b2f8, interval_old, interval_na, &na_lookup_interval_rest) ? "yes" : "no");
        l_info("[LOOKUP] saved text coded in one go: %s", string_new && na_tune_redirect(0xb687fc, space_old, space_na, &na_lookup_space_rest) ? "yes" : "no");
    }
}
