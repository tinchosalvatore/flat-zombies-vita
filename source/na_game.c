/*
 * The game is made for touch only. These helpers let the Vita's buttons and
 * sticks play it: they find the running level's Player object and use the
 * game's own methods and on-screen buttons.
 */
#include "na_game.h"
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

static void *player_class, *current_field, *aim_method, *press_method;
static float (*get_time_scale)(void *);
static float (*get_unscaled)(void *);
static int (*is_active)(void *, void *);
static size_t off_dead, off_mover, off_reload, off_main, off_addon, off_use, off_left, off_kick;
static int state = 0; // 0: not looked up, 1: ready, -1: something is missing (touch only)

static void *find_class(const char *ns, const char *name) {
    void *(*domain_get)(void) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_domain_get");
    void **(*assemblies)(void *, size_t *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_domain_get_assemblies");
    void *(*image)(void *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_assembly_get_image");
    size_t n = 0;
    void **as = assemblies(domain_get(), &n), *c = NULL;
    for (size_t i = 0; i < n && !c; i++) c = class_from_name(image(as[i]), ns, name);
    if (!c) l_warn("[GAME] class %s not found", name);
    return c;
}

static size_t offset_of(void *cls, const char *name) {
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
    player_class = find_class("", "Player");
    void *mover = find_class("", "PlayerMove");
    off_dead = offset_of(player_class, "isDead");
    off_mover = offset_of(player_class, "moverCache");
    off_reload = offset_of(player_class, "buttonReload");
    off_main = offset_of(player_class, "buttonMainWeapon");
    off_addon = offset_of(player_class, "buttonAddonWeapon");
    off_use = offset_of(player_class, "buttonUse");
    off_left = offset_of(mover, "buttonMoveLeft");
    off_kick = offset_of(mover, "buttonStrikeLeg");
    current_field = player_class ? class_get_field(player_class, "current") : NULL;
    if (!current_field) state = -1;
    aim_method = method_of(player_class, "AimToPoint", 1);
    press_method = method_of(find_class("UnityEngine.UI", "Button"), "Press", 0);
    void *m = method_of(find_class("UnityEngine", "Time"), "get_timeScale", 0);
    if (m) get_time_scale = *(void **)m; // MethodInfo.methodPointer comes first
    m = method_of(find_class("UnityEngine", "Time"), "get_unscaledTime", 0);
    if (m) get_unscaled = *(void **)m;
    m = method_of(find_class("UnityEngine", "Behaviour"), "get_isActiveAndEnabled", 0);
    if (m) is_active = *(void **)m;
    l_info("[GAME] controls: %s", state == 1 ? "ready" : "not available, touch only");
}

// A Unity object that still exists: destroyed ones keep a null native pointer (m_CachedPtr)
static void *alive(void *o) { return o && *(void **)((uint8_t *)o + 8) ? o : NULL; }
static void *field(void *o, size_t off) { return o ? alive(*(void **)((uint8_t *)o + off)) : NULL; }

static void *player(void) {
    if (state != 1) return NULL;
    // the static fields exist once the game has used the class (Il2CppClass.static_fields)
    if (!*(void **)((uint8_t *)player_class + 0x5c)) return NULL;
    void *p = NULL;
    static_get(current_field, &p);
    return alive(p);
}

static int shown(void *button) { return button && is_active(button, NULL); }

float na_game_time(void) { return state == 1 && get_unscaled ? get_unscaled(NULL) : 0.0f; }

void na_game_poll(na_game_state *st) {
    memset(st, 0, sizeof(*st));
    extern volatile int na_egl_swap_count;
    if (na_egl_swap_count < 100) return; // IL2CPP starts during the first frames
    if (!state) look_up();
    void *p = player();
    if (!p || *((uint8_t *)p + off_dead) || get_time_scale(NULL) == 0.0f || !shown(p)) return;
    st->playing = 1;
    void *mover = field(p, off_mover);
    st->can_move = shown(field(mover, off_left));
    st->can_kick = shown(field(mover, off_kick));
}

static void call(void *method, void *obj, void *arg) {
    void *args[1] = { arg }, *exc = NULL;
    invoke(method, obj, args, &exc);
    static int warned = 0;
    if (exc && warned++ < 5) l_warn("[GAME] the game threw an exception in a call from the controls");
}

void na_game_aim(float x, float y) {
    void *p = player();
    if (!p) return;
    // AimToPoint only reads PointerEventData.position (+0xf0), pixels from the bottom left
    static uint32_t event[96];
    float pos[2] = { x, SCREEN_H - 1 - y };
    memcpy((uint8_t *)event + 0xf0, pos, sizeof(pos));
    call(aim_method, p, event);
}

void na_game_press(na_game_action a) {
    void *p = player();
    if (!p) return;
    void *b = NULL;
    if (a == NA_GAME_RELOAD) b = field(p, off_reload);
    else if (a == NA_GAME_USE) b = field(p, off_use);
    else {
        // the switch button is one of two, whichever shows
        b = field(p, off_main);
        if (!shown(b)) b = field(p, off_addon);
    }
    if (shown(b)) call(press_method, b, NULL);
}
