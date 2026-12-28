/*
 * The game is made for touch only. These helpers let the Vita's buttons and
 * sticks play it: they find the running level's Player object and use the
 * game's own methods and on-screen buttons.
 */
#include "na_game.h"
#include "na_gcpark.h"
#include "utils/utils.h"
#include "na_menu.h"
#include "na_trophy.h"
#include "na_modules.h"
#include "utils/logger.h"

#include <stdint.h>
#include <string.h>

#define SCREEN_H 544

// il2cpp API and what is looked up through it, once
static void *(*class_from_name)(void *, const char *, const char *);
static void *(*class_get_method)(void *, const char *, int);
static void *(*class_get_field)(void *, const char *);
static size_t (*field_offset)(void *);
static void (*static_get)(void *, void *);
static void *(*invoke)(void *, void *, void **, void **);

static void *player_class, *current_field, *aim_method, *press_method, *mover_method;
static float (*get_time_scale)(void *);
static float (*get_unscaled)(void *);
static int (*is_active)(void *, void *);
static size_t off_dead, off_mover, off_reload, off_main, off_addon, off_use, off_left, off_right, off_kick;
static int state = 0; // 0: not looked up, 1: ready, -1: something is missing (touch only)

void *na_game_class(const char *ns, const char *name) {
    void *(*domain_get)(void) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_domain_get");
    void **(*assemblies)(void *, size_t *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_domain_get_assemblies");
    void *(*image)(void *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_assembly_get_image");
    size_t n = 0;
    void **as = assemblies(domain_get(), &n), *c = NULL;
    for (size_t i = 0; i < n && !c; i++) c = class_from_name(image(as[i]), ns, name);
    if (!c) l_warn("[GAME] class %s not found", name);
    return c;
}

size_t na_game_offset(void *cls, const char *name) {
    void *f = cls ? class_get_field(cls, name) : NULL;
    if (!f) {
        l_warn("[GAME] field %s not found", name);
        state = -1;
        return 0;
    }
    return field_offset(f);
}

static void *method_of(void *cls, const char *name, int argc) {
    void *m = cls ? class_get_method(cls, name, argc) : NULL;
    if (!m) {
        l_warn("[GAME] method %s not found", name);
        state = -1;
    }
    return m;
}

static void look_up(void) {
    state = 1;
#define API(v, name) v = (void *)na_module_symbol(NA_LIB_IL2CPP, name); if (!v) { state = -1; return; }
    API(class_from_name, "il2cpp_class_from_name")
    API(class_get_method, "il2cpp_class_get_method_from_name")
    API(class_get_field, "il2cpp_class_get_field_from_name")
    API(field_offset, "il2cpp_field_get_offset")
    API(static_get, "il2cpp_field_static_get_value")
    API(invoke, "il2cpp_runtime_invoke")
    player_class = na_game_class("", "Player");
    void *mover = na_game_class("", "PlayerMove");
    off_dead = na_game_offset(player_class, "isDead");
    off_mover = na_game_offset(player_class, "moverCache");
    off_reload = na_game_offset(player_class, "buttonReload");
    off_main = na_game_offset(player_class, "buttonMainWeapon");
    off_addon = na_game_offset(player_class, "buttonAddonWeapon");
    off_use = na_game_offset(player_class, "buttonUse");
    off_left = na_game_offset(mover, "buttonMoveLeft");
    off_right = na_game_offset(mover, "buttonMoveRight");
    off_kick = na_game_offset(mover, "buttonStrikeLeg");
    current_field = player_class ? class_get_field(player_class, "current") : NULL;
    if (!current_field) state = -1;
    aim_method = method_of(player_class, "AimToPoint", 1);
    mover_method = method_of(player_class, "get_mover", 0);
    press_method = method_of(na_game_class("UnityEngine.UI", "Button"), "Press", 0);
    void *m = method_of(na_game_class("UnityEngine", "Time"), "get_timeScale", 0);
    if (m) get_time_scale = *(void **)m; // MethodInfo.methodPointer comes first
    m = method_of(na_game_class("UnityEngine", "Time"), "get_unscaledTime", 0);
    if (m) get_unscaled = *(void **)m;
    m = method_of(na_game_class("UnityEngine", "Behaviour"), "get_isActiveAndEnabled", 0);
    if (m) is_active = *(void **)m;
    l_info("[GAME] controls: %s", state == 1 ? "ready" : "not available, touch only");
    na_trophy_look_up();
    if (state == 1) na_menu_look_up();
}

// A Unity object that still exists: destroyed ones keep a null native pointer (m_CachedPtr)
void *na_game_alive(void *o) { return o && *(void **)((uint8_t *)o + 8) ? o : NULL; }
void *na_game_field(void *o, size_t off) { return o ? na_game_alive(*(void **)((uint8_t *)o + off)) : NULL; }

/*
 * Player.OnDestroy clears Player.current whoever it belongs to. When a room is left, the player of
 * the next one is made before the old one is destroyed, so it stays empty and the controls did
 * nothing. The player that is being updated is used then: it is kept by a hook on Player.Update.
 */
int na_tune_redirect(uint32_t offset, const uint32_t old[2], void *to, uintptr_t *rest);
extern volatile int na_egl_swap_count;
__attribute__((used)) uintptr_t na_game_update_rest, na_game_aim_rest;
static void *updated = NULL;
static int updated_at = -1000;
static int aim_held = 0;
static float held_x, held_y;
void player_update_real(void *p, void *method);
void aim_real(void *p, void *event, void *method);
__asm__(".text\n.arm\n.align 2\n"
        ".type player_update_real, %function\nplayer_update_real: push {r4, r5, r6, lr}\n vpush {d8-d11}\n ldr r12, =na_game_update_rest\n ldr pc, [r12]\n"
        ".type aim_real, %function\naim_real: push {r4, r5, r6, r7, r8, r9, r10, lr}\n vpush {d8-d10}\n ldr r12, =na_game_aim_rest\n ldr pc, [r12]\n.ltorg\n");

static void player_update_na(void *p, void *method) {
    updated = p;
    updated_at = na_egl_swap_count;
    player_update_real(p, method);
    void na_spawn_frame(void); // na_spawn.c
    na_spawn_frame();
    static void *known = NULL;
    if (p != known) {
        na_gc_level();
        na_trophy_player(p);
    }
    known = p;
    void na_lookup_frame(void); // na_lookup.c
    na_lookup_frame();
}

// PointerEventData.position (+0xf0): pixels from the bottom left
static void aim_na(void *p, void *event, void *method) {
    if (!event || !aim_held) {
        aim_real(p, event, method);
        return;
    }
    float *pos = (float *)((uint8_t *)event + 0xf0), was[2] = { pos[0], pos[1] };
    pos[0] = held_x;
    pos[1] = SCREEN_H - 1 - held_y;
    aim_real(p, event, method);
    pos[0] = was[0];
    pos[1] = was[1];
}

void na_game_aim_hold(int on, float x, float y) {
    aim_held = on;
    held_x = x;
    held_y = y;
}

static void no_damage(void) {}

void na_game_hooks(void) {
    static const uint32_t update_old[2] = { 0xE92D4070, 0xED2D8B08 }, aim_old[2] = { 0xE92D47F0, 0xED2D8B06 };
    int a = na_tune_redirect(0xa90b20, update_old, player_update_na, &na_game_update_rest);
    int b = na_tune_redirect(0xa928ec, aim_old, aim_na, &na_game_aim_rest);
    if (file_exists(DATA_PATH "inmortal.txt")) { // test: scripts that have to live long enough
        static const uint32_t damage_old[2] = { 0xE92D4070, 0xED2D8B04 };
        static uintptr_t rest;
        l_warn("[GAME] inmortal.txt: the player takes no damage: %d", na_tune_redirect(0xa90190, damage_old, no_damage, &rest));
    }
    na_trophy_hooks();
    l_info("[GAME] hooks: player %s, aim %s", a ? "yes" : "no", b ? "yes" : "no");
}

static void *player(void) {
    if (state != 1) return NULL;
    // the static fields exist once the game has used the class (Il2CppClass.static_fields)
    if (!*(void **)((uint8_t *)player_class + 0x5c)) return NULL;
    void *p = NULL;
    static_get(current_field, &p);
    if (na_game_alive(p)) return p;
    if (na_egl_swap_count - updated_at > 2) return NULL;
    static void *told = NULL;
    if (told != updated) l_info("[GAME] Player.current is empty: using the player that is being updated");
    told = updated;
    return na_game_alive(updated);
}

/*
 * What walks and kicks. The game fills moverCache the first time it needs it, which in Rooms is
 * the first touch on those buttons: until then the pad found nothing to walk with.
 */
static void *mover_of(void *p) {
    void *m = na_game_field(p, off_mover);
    if (p && !m) m = na_game_alive(na_game_call(mover_method, p, NULL, NULL));
    return m;
}

int na_game_shown(void *button) { return button && is_active(button, NULL); }

float na_game_time(void) { return state == 1 && get_unscaled ? get_unscaled(NULL) : 0.0f; }

void na_game_poll(na_game_state *st) {
    memset(st, 0, sizeof(*st));
    if (na_egl_swap_count < 100) return; // IL2CPP starts during the first frames
    if (!state) look_up();
    void *p = player();
    int why = !p ? 1 : *((uint8_t *)p + off_dead) ? 2 : get_time_scale(NULL) == 0.0f ? 3 : !na_game_shown(p) ? 4 : 0;
    static int before = -1;
    if (why != before) {
        static const char *text[] = { "playing", "no player", "the player died", "time stopped", "the player is off" };
        l_info("[GAME] controls: %s", text[why]);
        before = why;
        if (why == 2) na_trophy_new_level();
        if (why) na_gc_calm(); // paused, dead or gone: nobody sees a stop now
    }
    if (why) return;
    st->playing = 1;
    void *mover = mover_of(p);
    st->can_move = na_game_shown(na_game_field(mover, off_left));
    st->can_kick = na_game_shown(na_game_field(mover, off_kick));
}

void *na_game_call(void *method, void *obj, void *a, void *b) {
    void *args[2] = { a, b }, *exc = NULL;
    void *r = invoke(method, obj, args, &exc);
    static int warned = 0;
    if (exc && warned++ < 5) l_warn("[GAME] the game threw an exception in a call from the controls");
    return exc ? NULL : r;
}

void na_game_aim(float x, float y) {
    void *p = player();
    if (!p) return;
    // AimToPoint only reads PointerEventData.position (+0xf0), pixels from the bottom left
    static uint32_t event[96];
    float pos[2] = { x, SCREEN_H - 1 - y };
    memcpy((uint8_t *)event + 0xf0, pos, sizeof(pos));
    na_game_call(aim_method, p, event, NULL);
}

void na_game_press(na_game_action a) {
    void *p = player();
    if (!p) return;
    void *b = NULL;
    if (a == NA_GAME_RELOAD) b = na_game_field(p, off_reload);
    else if (a == NA_GAME_USE) b = na_game_field(p, off_use);
    else {
        // the switch button is one of two, whichever shows
        b = na_game_field(p, off_main);
        if (!na_game_shown(b)) b = na_game_field(p, off_addon);
    }
    if (na_game_shown(b)) na_game_call(press_method, b, NULL, NULL);
}

void na_game_hud(void *b[6]) {
    void *p = player(), *mover = mover_of(p);
    b[0] = na_game_field(p, off_main);
    b[1] = na_game_field(p, off_addon);
    b[2] = na_game_field(p, off_reload);
    b[3] = na_game_field(mover, off_left);
    b[4] = na_game_field(mover, off_right);
    b[5] = na_game_field(mover, off_kick);
}
