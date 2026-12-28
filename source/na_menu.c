/*
 * Menu navigation, menu music and the on-screen buttons.
 *
 * Every control of the game is a UnityEngine.UI.Selectable, and Unity keeps a
 * list of the active ones. The D-pad picks the nearest one in its direction by
 * where they are on the screen, and Cross puts a finger on it, so each control reacts as
 * it does to a touch. Unity's own gamepad navigation was not used: it depends on
 * how each menu was set up, and it doesn't scroll the lists.
 *
 * A control only counts if a touch there would reach it (the game's own raycast):
 * what lies under an open window is left out. In a list, those scrolled out of view
 * count too, and going to one scrolls to it.
 */
#include "na_menu.h"
#include "na_game.h"
#include "na_modules.h"
#include "na_trophy.h"
#include "utils/logger.h"

#include <stdint.h>
#include <string.h>

#define W 960
#define H 544
#define MAX_CONTROLS 256

typedef struct { float x, y; } vec2;
typedef struct { float x, y, z; } vec3;
typedef struct { float x0, y0, x1, y1; } box; // pixels, from the top left

static int ready = 0;

static void *(*array_new)(void *, size_t);
static void *(*object_new)(void *);
static uint32_t (*gchandle_new)(void *, int);
static void *(*class_get_type)(void *), *(*type_get_object)(void *);
static int (*assignable)(void *, void *);
static void *(*method_param)(void *, uint32_t);
static char *(*type_name)(void *);
static void *(*class_methods)(void *, void **);
static const char *(*method_name)(void *);
static uint32_t (*method_argc)(void *);

static void *type_scroll, *type_canvas, *type_group;
static void *class_slider, *class_scrollbar, *class_menu;
static void *controls;  // Selectable[]
static void *corners;   // Vector3[4]
static void *event;     // a PointerEventData
static void *m_group, *m_raycast, *m_module, *m_slider_set;
static size_t off_results, off_music;

// Compiled methods, called directly: (this, arguments, MethodInfo)
static int (*all_selectables)(void *, void *);
static int (*interactable)(void *, void *);
static void *(*transform_of)(void *, void *), *(*object_of)(void *, void *), *(*object_transform)(void *, void *);
static void *(*object_in_parent)(void *, void *, int, void *);
static int in_parent_args; // GetComponentInParent(Type) or (Type, bool includeInactive)
static int (*child_of)(void *, void *, void *);
static void (*world_corners)(void *, void *, void *);
static vec3 (*get_position)(void *, void *);
static void (*set_position)(void *, vec3, void *);
static void *(*root_canvas)(void *, void *), *(*canvas_camera)(void *, void *);
static int (*canvas_mode)(void *, void *);
static vec2 (*to_screen)(void *, vec3, void *);
static void *(*scroll_view)(void *, void *), *(*scroll_content)(void *, void *);
static void (*scroll_stop)(void *, void *);
static void *(*event_system)(void *);
static float (*slider_value)(void *, void *), (*slider_min)(void *, void *), (*slider_max)(void *, void *);
static int (*slider_whole)(void *, void *);
static void (*set_mute)(void *, int, void *);
static void (*menu_awake)(void *, void *);

static void *has(void *cls, const char *name, uint32_t argc, const char *first) {
    void *it = NULL, *m;
    for (void *c = cls; c && (m = class_methods(c, &it));) {
        if (strcmp(method_name(m), name) != 0 || method_argc(m) != argc) continue;
        if (first && strcmp(type_name(method_param(m, 0)), first) != 0) continue;
        return m;
    }
    return NULL;
}

static void *find(void *cls, const char *name, uint32_t argc, const char *first) {
    void *m = has(cls, name, argc, first);
    if (m) return m;
    l_warn("[MENU] method %s not found", name);
    ready = 0;
    return NULL;
}

static void *code(void *cls, const char *name, uint32_t argc, const char *first) {
    void *m = find(cls, name, argc, first);
    return m ? *(void **)m : NULL; // MethodInfo.methodPointer
}

static void *kept(void *o) { // a managed object only the port refers to
    if (o) gchandle_new(o, 1);
    else ready = 0;
    return o;
}

static void *type_object(void *cls) { return cls ? kept(type_get_object(class_get_type(cls))) : NULL; }

// The menu's music never plays: muted as soon as the menu exists
static void mute_music(void *menu) {
    void *music = na_game_field(menu, off_music);
    if (music) set_mute(music, 1, NULL);
    l_info("[MENU] music %s", music ? "muted" : "not found");
}

static int menu_opened = 0; // for the credit: the menu's texts are looked for again

static void menu_awake_muted(void *self, void *method) {
    menu_awake(self, method);
    menu_opened = 1;
    na_trophy_new_level();
    mute_music(self);
}

void na_menu_look_up(void) {
    ready = 1;
#define API(v, name) v = (void *)na_module_symbol(NA_LIB_IL2CPP, name); if (!v) { l_warn("[MENU] no %s", name); ready = 0; return; }
    API(array_new, "il2cpp_array_new")
    API(object_new, "il2cpp_object_new")
    API(gchandle_new, "il2cpp_gchandle_new")
    API(class_get_type, "il2cpp_class_get_type")
    API(type_get_object, "il2cpp_type_get_object")
    API(assignable, "il2cpp_class_is_assignable_from")
    API(method_param, "il2cpp_method_get_param")
    API(type_name, "il2cpp_type_get_name")
    API(class_methods, "il2cpp_class_get_methods")
    API(method_name, "il2cpp_method_get_name")
    API(method_argc, "il2cpp_method_get_param_count")
    const char *ui = "UnityEngine.UI", *ev = "UnityEngine.EventSystems", *ue = "UnityEngine";
    void *selectable = na_game_class(ui, "Selectable"), *component = na_game_class(ue, "Component");
    void *object = na_game_class(ue, "GameObject"), *transform = na_game_class(ue, "Transform");
    void *rect = na_game_class(ue, "RectTransform"), *canvas = na_game_class(ue, "Canvas");
    void *scroll = na_game_class(ui, "ScrollRect"), *system = na_game_class(ev, "EventSystem");
    void *data = na_game_class(ev, "PointerEventData"), *module = na_game_class(ev, "BaseInputModule");
    void *group = na_game_class(ue, "CanvasGroup"), *util = na_game_class(ue, "RectTransformUtility");
    void *vector = na_game_class(ue, "Vector3"), *audio = na_game_class(ue, "AudioSource");
    void *all = na_game_class(ue, "Object");
    class_slider = na_game_class(ui, "Slider");
    class_scrollbar = na_game_class(ui, "Scrollbar");
    class_menu = na_game_class("", "GameMenu");
    if (!selectable || !component || !object || !transform || !rect || !canvas || !scroll || !system || !data ||
        !module || !group || !util || !vector || !audio || !all || !class_slider || !class_scrollbar || !class_menu) {
        ready = 0;
        return;
    }
    all_selectables = code(selectable, "AllSelectablesNoAlloc", 1, NULL);
    interactable = code(selectable, "IsInteractable", 0, NULL);
    transform_of = code(component, "get_transform", 0, NULL);
    object_of = code(component, "get_gameObject", 0, NULL);
    object_transform = code(object, "get_transform", 0, NULL);
    in_parent_args = has(object, "GetComponentInParent", 1, "System.Type") ? 1 : 2;
    object_in_parent = code(object, "GetComponentInParent", in_parent_args, "System.Type");
    child_of = code(transform, "IsChildOf", 1, NULL);
    world_corners = code(rect, "GetWorldCorners", 1, NULL);
    get_position = code(transform, "get_position", 0, NULL);
    set_position = code(transform, "set_position", 1, NULL);
    root_canvas = code(canvas, "get_rootCanvas", 0, NULL);
    canvas_camera = code(canvas, "get_worldCamera", 0, NULL);
    canvas_mode = code(canvas, "get_renderMode", 0, NULL);
    to_screen = code(util, "WorldToScreenPoint", 2, NULL);
    scroll_view = code(scroll, "get_viewRect", 0, NULL);
    scroll_content = code(scroll, "get_content", 0, NULL);
    scroll_stop = code(scroll, "StopMovement", 0, NULL);
    event_system = code(system, "get_current", 0, NULL);
    slider_value = code(class_slider, "get_value", 0, NULL);
    slider_min = code(class_slider, "get_minValue", 0, NULL);
    slider_max = code(class_slider, "get_maxValue", 0, NULL);
    slider_whole = code(class_slider, "get_wholeNumbers", 0, NULL);
    m_slider_set = find(class_slider, "set_value", 1, NULL);
    m_group = find(object, "AddComponent", 1, "System.Type");
    m_raycast = find(system, "RaycastAll", 2, NULL);
    m_module = find(system, "get_currentInputModule", 0, NULL);
    set_mute = code(audio, "set_mute", 1, NULL);
    off_results = na_game_offset(module, "m_RaycastResultCache");
    off_music = na_game_offset(class_menu, "music");
    type_scroll = type_object(scroll);
    type_canvas = type_object(canvas);
    type_group = type_object(group);
    controls = kept(array_new(selectable, MAX_CONTROLS));
    corners = kept(array_new(vector, 4));
    event = kept(object_new(data));
    void *awake = find(class_menu, "Awake", 0, NULL), *search = find(all, "FindObjectsOfType", 1, "System.Type");
    if (!off_results || !off_music) ready = 0;
    l_info("[MENU] navigation: %s", ready ? "ready" : "not available, use the cursor");
    if (!ready) return;

    // Menus opened from now on, and the one already there
    menu_awake = *(void **)awake;
    *(void **)awake = (void *)menu_awake_muted;
    void *found = na_game_call(search, NULL, type_object(class_menu), NULL);
    for (int i = 0; found && i < *(int *)((uint8_t *)found + 12); i++)
        mute_music(((void **)((uint8_t *)found + 16))[i]);
    menu_opened = 1;
}

/*
 * The port's credit, on the same line as the game's name and version at the bottom of the main menu; the
 * game's own author is at the right of it. The game writes that text after the menu opens, and again when the language
 * changes, so it is looked at twice a second and completed if the credit is not there.
 */
#define CREDIT "  |  PS Vita port by tinchosalvatore"
typedef struct { void *klass, *monitor; int length; uint16_t chars[]; } string;

static int starts_with(const string *s, const char *with) {
    int n = strlen(with);
    if (!s || s->length < n) return 0;
    for (int i = 0; i < n; i++) if (s->chars[i] != (uint8_t)with[i]) return 0;
    return 1;
}

void na_menu_credit(void) {
    static void *(*string_new)(const char *) = NULL;
    static void (*gchandle_free)(uint32_t) = NULL;
    static string *(*get_text)(void *, void *);
    static void *m_set, *m_overflow, *m_search, *type_text;
    static void *label = NULL;
    static uint32_t handle = 0;
    static int state = 0, wait = 0, tries = 0;
    if (!ready || state < 0 || ++wait < 30) return;
    wait = 0;
    if (!state) {
        void *text = na_game_class("UnityEngine.UI", "Text");
        string_new = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_string_new");
        gchandle_free = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_free");
        get_text = text ? has(text, "get_text", 0, NULL) : NULL;
        m_set = text ? has(text, "set_text", 1, NULL) : NULL;
        m_overflow = text ? has(text, "set_horizontalOverflow", 1, NULL) : NULL;
        m_search = has(na_game_class("UnityEngine", "Object"), "FindObjectsOfType", 1, "System.Type");
        if (get_text) get_text = *(void **)get_text; // MethodInfo.methodPointer
        state = string_new && gchandle_free && get_text && m_set && m_overflow && m_search ? 1 : -1;
        if (state < 0) {
            l_warn("[MENU] credit: not available");
            return;
        }
        type_text = type_object(text);
    }
    if (menu_opened) {
        menu_opened = 0;
        tries = 10;
    }
    if (!na_game_alive(label)) {
        if (handle) gchandle_free(handle);
        handle = 0;
        label = NULL;
        if (tries <= 0) return;
        tries--;
        uint8_t *all = na_game_call(m_search, NULL, type_text, NULL);
        for (int i = 0; all && !label && i < *(int *)(all + 12); i++) {
            void *t = ((void **)(all + 16))[i];
            if (na_game_alive(t) && starts_with(get_text(t, NULL), "Flat Zombies: Cleanup")) label = t;
        }
        if (!label) return;
        handle = gchandle_new(label, 0);
    }
    string *s = get_text(label, NULL);
    int n = s ? s->length : 0, c = strlen(CREDIT);
    if (!starts_with(s, "Flat Zombies: Cleanup") || n > 90) return;
    if (n >= c && s->chars[n - 1] == 'e' && s->chars[n - c + 2] == '|') return; // already there
    char line[160];
    for (int i = 0; i < n; i++) line[i] = s->chars[i] < 128 ? s->chars[i] : ' ';
    strcpy(line + n, CREDIT);
    int overflow = 1; // HorizontalWrapMode.Overflow: the box is as wide as the version alone
    na_game_call(m_overflow, label, &overflow, NULL);
    na_game_call(m_set, label, string_new(line), NULL);
    l_info("[MENU] credit: \"%s\"", line);
}

static void *in_parent(void *component, void *type) {
    void *object = object_of(component, NULL);
    if (!object) return NULL;
    // with one argument the MethodInfo comes third, and is not used
    return in_parent_args == 1 ? ((void *(*)(void *, void *, void *))object_in_parent)(object, type, NULL)
                               : object_in_parent(object, type, 0, NULL);
}

/*
 * Geometry
 */
// Where a RectTransform is on the screen; unit: world units per pixel
static int screen_box(void *rect, void *component, box *b, float *unit) {
    void *canvas = in_parent(component, type_canvas);
    if (!na_game_alive(rect) || !na_game_alive(canvas)) return 0;
    canvas = root_canvas(canvas, NULL);
    if (!na_game_alive(canvas)) return 0;
    void *camera = canvas_mode(canvas, NULL) == 0 ? NULL : canvas_camera(canvas, NULL); // 0: overlay, already pixels
    if (!na_game_alive(camera)) camera = NULL;
    world_corners(rect, corners, NULL);
    vec3 *c = (vec3 *)((uint8_t *)corners + 16);
    vec2 a = to_screen(camera, c[0], NULL), d = to_screen(camera, c[2], NULL);
    b->x0 = a.x < d.x ? a.x : d.x;
    b->x1 = a.x < d.x ? d.x : a.x;
    b->y0 = H - (a.y < d.y ? d.y : a.y);
    b->y1 = H - (a.y < d.y ? a.y : d.y);
    float world = c[2].y - c[0].y, pixels = b->y1 - b->y0;
    if (unit) *unit = pixels > 0 ? (world < 0 ? -world : world) / pixels : 1;
    return b->x1 - b->x0 >= 4 && pixels >= 4;
}

static void cut(box *b, const box *by) {
    if (b->x0 < by->x0) b->x0 = by->x0;
    if (b->y0 < by->y0) b->y0 = by->y0;
    if (b->x1 > by->x1) b->x1 = by->x1;
    if (b->y1 > by->y1) b->y1 = by->y1;
}

static int empty(const box *b) { return b->x1 - b->x0 < 8 || b->y1 - b->y0 < 8; }

// Whether the first thing a touch would hit there is part of `transform`
static int touch_reaches(float x, float y, void *transform) {
    void *system = na_game_alive(event_system(NULL));
    void *module = system ? na_game_alive(na_game_call(m_module, system, NULL, NULL)) : NULL;
    void *results = module ? *(void **)((uint8_t *)module + off_results) : NULL; // List<RaycastResult>
    if (!results) return 0;
    vec2 at = { x, H - y };
    memcpy((uint8_t *)event + 0xf0, &at, sizeof(at)); // PointerEventData.position
    na_game_call(m_raycast, system, event, results);
    if (*(int *)((uint8_t *)results + 12) < 1) return 0;
    void *hit = na_game_alive(*(void **)(*(uint8_t **)((uint8_t *)results + 8) + 16)); // [0].gameObject
    return hit && child_of(object_transform(hit, NULL), transform, NULL);
}

/*
 * Controls
 */
typedef struct {
    void *control, *transform, *scroll;
    box b;       // all of it
    box seen;    // what of it is in view
    vec2 tap;    // where it reacts, 0..1 across it
    float unit;
} item;

static item sel;           // control NULL: nothing selected
static uint32_t sel_handle; // keeps the managed object while it is selected
static const box screen = { 0, 0, W, H };

static int measure(void *control, item *it) {
    it->control = control;
    if (!na_game_alive(control) || !na_game_shown(control) || !interactable(control, NULL)) return 0;
    it->transform = transform_of(control, NULL);
    if (!screen_box(it->transform, control, &it->b, &it->unit)) return 0;
    it->seen = it->b;
    cut(&it->seen, &screen);
    it->scroll = na_game_alive(in_parent(control, type_scroll));
    box view;
    if (it->scroll && screen_box(scroll_view(it->scroll, NULL), it->scroll, &view, NULL)) cut(&it->seen, &view);
    return 1;
}

static int reachable(item *it) {
    static const vec2 spots[] = { { 0.5f, 0.5f }, { 0.1f, 0.5f }, { 0.9f, 0.5f }, { 0.25f, 0.5f }, { 0.5f, 0.2f }, { 0.5f, 0.8f } };
    it->tap = spots[0];
    if (!empty(&it->seen)) {
        for (int i = 0; i < (int)(sizeof(spots) / sizeof(spots[0])); i++) {
            float x = it->seen.x0 + spots[i].x * (it->seen.x1 - it->seen.x0);
            float y = it->seen.y0 + spots[i].y * (it->seen.y1 - it->seen.y0);
            if (!touch_reaches(x, y, it->transform)) continue;
            it->tap = spots[i];
            return 1;
        }
        return 0;
    }
    // Scrolled out of view: reachable if its list is
    box view;
    if (!it->scroll || !screen_box(scroll_view(it->scroll, NULL), it->scroll, &view, NULL)) return 0;
    cut(&view, &screen);
    return !empty(&view) && touch_reaches((view.x0 + view.x1) / 2, (view.y0 + view.y1) / 2, transform_of(it->scroll, NULL));
}

static int list(item *out, int max) {
    int n = all_selectables(controls, NULL), k = 0;
    for (int i = 0; i < n && i < MAX_CONTROLS && k < max; i++) {
        void *c = ((void **)((uint8_t *)controls + 16))[i];
        if (!c || assignable(class_scrollbar, *(void **)c) || !measure(c, &out[k])) continue;
        const box *b = &out[k].b;
        // the invisible sheet behind an open list, which closes it
        if ((b->x1 - b->x0) * (b->y1 - b->y0) > 0.6f * W * H) continue;
        k++;
    }
    return k;
}

static void choose(const item *it) {
    static void (*gchandle_free)(uint32_t) = NULL;
    if (!gchandle_free) gchandle_free = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gchandle_free");
    if (sel_handle && gchandle_free) gchandle_free(sel_handle);
    sel_handle = 0;
    if (!it) {
        sel.control = NULL;
        return;
    }
    sel = *it;
    sel_handle = gchandle_new(sel.control, 1);
}

static float gap(float a0, float a1, float b0, float b1) { return b0 > a1 ? b0 - a1 : a0 > b1 ? a0 - b1 : 0; }

// Scrolls its list so that all of the selected control shows
static void bring_into_view(void) {
    box view;
    if (!sel.scroll || !screen_box(scroll_view(sel.scroll, NULL), sel.scroll, &view, NULL)) return;
    cut(&view, &screen);
    float dy = 0, dx = 0;
    if (sel.b.y1 - sel.b.y0 <= view.y1 - view.y0) {
        if (sel.b.y0 < view.y0) dy = view.y0 - sel.b.y0;
        else if (sel.b.y1 > view.y1) dy = view.y1 - sel.b.y1;
    }
    if (sel.b.x1 - sel.b.x0 <= view.x1 - view.x0) {
        if (sel.b.x0 < view.x0) dx = view.x0 - sel.b.x0;
        else if (sel.b.x1 > view.x1) dx = view.x1 - sel.b.x1;
    }
    void *content = na_game_alive(scroll_content(sel.scroll, NULL));
    if (!content || (dy > -1 && dy < 1 && dx > -1 && dx < 1)) return;
    vec3 p = get_position(content, NULL);
    p.x += dx * sel.unit;
    p.y -= dy * sel.unit;
    scroll_stop(sel.scroll, NULL);
    set_position(content, p, NULL);
}

static item found[MAX_CONTROLS];

static void log_choice(void) {
#ifndef NA_RELEASE
    const char *(*name)(void *) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_class_get_name");
    l_info("[MENU] selected: %s at %d,%d %dx%d", name(*(void **)sel.control), (int)sel.b.x0, (int)sel.b.y0,
           (int)(sel.b.x1 - sel.b.x0), (int)(sel.b.y1 - sel.b.y0));
#endif
}

static void select_first(void) {
    int n = list(found, MAX_CONTROLS);
    for (;;) { // the top left one that a touch reaches
        int best = -1;
        float score = 0;
        for (int i = 0; i < n; i++) {
            if (!found[i].control || empty(&found[i].seen)) continue;
            float s = found[i].b.y0 * 2 + found[i].b.x0;
            if (best < 0 || s < score) { best = i; score = s; }
        }
        if (best < 0) return;
        if (reachable(&found[best])) {
            choose(&found[best]);
            log_choice();
            return;
        }
        found[best].control = NULL;
    }
}

static int move_slider(na_menu_dir dir) {
    if (!assignable(class_slider, *(void **)sel.control)) return 0;
    int wide = sel.b.x1 - sel.b.x0 >= sel.b.y1 - sel.b.y0;
    if (wide != (dir == NA_MENU_LEFT || dir == NA_MENU_RIGHT)) return 0;
    float lo = slider_min(sel.control, NULL), hi = slider_max(sel.control, NULL), step = (hi - lo) / 20;
    if (slider_whole(sel.control, NULL) && step < 1) step = 1;
    float v = slider_value(sel.control, NULL) + (dir == NA_MENU_RIGHT || dir == NA_MENU_UP ? step : -step);
    v = v < lo ? lo : v > hi ? hi : v;
    na_game_call(m_slider_set, sel.control, &v, NULL);
    return 1;
}

void na_menu_move(na_menu_dir dir) {
    if (!ready) return;
    if (!sel.control) {
        select_first();
        return;
    }
    if (move_slider(dir)) return;
    box from = sel.b;
    float cx = (from.x0 + from.x1) / 2, cy = (from.y0 + from.y1) / 2;
    int n = list(found, MAX_CONTROLS);
    for (;;) {
        int best = -1;
        float score = 0;
        for (int i = 0; i < n; i++) {
            item *it = &found[i];
            if (!it->control || it->control == sel.control) continue;
            float x = (it->b.x0 + it->b.x1) / 2 - cx, y = (it->b.y0 + it->b.y1) / 2 - cy, along, across;
            if (dir == NA_MENU_UP || dir == NA_MENU_DOWN) {
                along = dir == NA_MENU_UP ? -y : y;
                across = gap(from.x0, from.x1, it->b.x0, it->b.x1) * 3 + (x < 0 ? -x : x) * 0.3f;
            } else {
                along = dir == NA_MENU_LEFT ? -x : x;
                across = gap(from.y0, from.y1, it->b.y0, it->b.y1) * 3 + (y < 0 ? -y : y) * 0.3f;
            }
            // beyond the selected one's edge, not just its center: a wide button in the row
            // above is not "to the right" of a narrow one
            float past = dir == NA_MENU_UP ? from.y0 - it->b.y1 : dir == NA_MENU_DOWN ? it->b.y0 - from.y1 :
                         dir == NA_MENU_LEFT ? from.x0 - it->b.x1 : it->b.x0 - from.x1;
            if (along < 4 || past < -12) continue;
            // out of view, only from inside the same list
            if (empty(&it->seen) && (!it->scroll || it->scroll != sel.scroll)) continue;
            float s = along + across;
            if (best < 0 || s < score) { best = i; score = s; }
        }
        if (best < 0) return;
        if (reachable(&found[best])) {
            choose(&found[best]);
            bring_into_view();
            log_choice();
            return;
        }
        found[best].control = NULL;
    }
}

void na_menu_leave(void) { if (sel.control) choose(NULL); }

int na_menu_update(int want) {
    static int wait = 0;
    if (!ready) return 0;
    if (sel.control) {
        vec2 tap = sel.tap;
        item now;
        if (measure(sel.control, &now) && !empty(&now.seen)) {
            sel = now;
            sel.tap = tap;
            // a window may have opened over it
            if (++wait >= 20) {
                wait = 0;
                if (!reachable(&sel)) choose(NULL);
            }
        } else choose(NULL);
        if (sel.control) return 1;
        wait = 0;
    }
    if (want && ++wait >= 15) {
        wait = 0;
        select_first();
    }
    return sel.control != NULL;
}

int na_menu_tap_point(float *x, float *y) {
    if (!sel.control) return 0;
    *x = sel.seen.x0 + sel.tap.x * (sel.seen.x1 - sel.seen.x0);
    *y = sel.seen.y0 + sel.tap.y * (sel.seen.y1 - sel.seen.y0);
    return 1;
}

int na_menu_frame(int *x0, int *y0, int *x1, int *y1) {
    if (!sel.control) return 0;
    *x0 = (int)sel.seen.x0;
    *y0 = (int)sel.seen.y0;
    *x1 = (int)sel.seen.x1;
    *y1 = (int)sel.seen.y1;
    return 1;
}

/*
 * The on-screen buttons, seen through a CanvasGroup: with alpha 0 they don't
 * show but still take touches, which is how the pad walks and kicks.
 */
void na_menu_hide_hud(int hide) {
    static struct { void *button, *group; } hud[6];
    static void (*set_alpha)(void *, float, void *) = NULL;
    static int hidden = 0;
    if (!ready || (!hide && !hidden)) return;
    if (!set_alpha) set_alpha = code(na_game_class("UnityEngine", "CanvasGroup"), "set_alpha", 1, NULL);
    void *buttons[6];
    na_game_hud(buttons);
    for (int i = 0; i < 6; i++) {
        if (!buttons[i]) continue;
        if (hud[i].button != buttons[i] || !na_game_alive(hud[i].group)) {
            void *group = na_game_call(m_group, object_of(buttons[i], NULL), type_group, NULL);
            if (!na_game_alive(group)) continue;
            hud[i].button = buttons[i];
            hud[i].group = group;
            gchandle_new(group, 1); // a few bytes per level
        }
        set_alpha(hud[i].group, hide ? 0.0f : 1.0f, NULL);
    }
    hidden = hide;
}
