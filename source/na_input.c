/*
 * Copyright (C) 2026 Vita port contributors
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

/**
 * @file  na_input.c
 * @brief Front touch and buttons as Android input events for Unity.
 *
 * Unity gets input through UnityPlayer.nativeInjectEvent(InputEvent, int).
 * The events here are our Java objects (jni_objects.c) with fields; Unity
 * reads them through MotionEvent/KeyEvent getters, which na_java.c answers
 * via na_input_event_call().
 *
 * Touch: one MotionEvent per change, like Android (DOWN, POINTER_DOWN, MOVE,
 * POINTER_UP, UP). Buttons: KeyEvents with gamepad key codes.
 */

#include "na_input.h"
#include "na_game.h"
#include "na_menu.h"
#include "na_trophy.h"

#include <stdio.h>
#include <string.h>

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>

#include "jni_objects.h"
#include "na_android.h"
#include "na_unity.h"
#include "utils/logger.h"
#include "utils/utils.h"

#define ACTION_DOWN 0
#define ACTION_UP 1
#define ACTION_MOVE 2
#define ACTION_POINTER_DOWN 5
#define ACTION_POINTER_UP 6

#define SOURCE_TOUCHSCREEN 0x00001002
#define SOURCE_GAMEPAD 0x00000401
#define SOURCE_KEYBOARD 0x00000101

#define MAX_POINTERS 10

typedef struct {
    int id;
    float x, y;
} touch_point;

static touch_point prev[MAX_POINTERS];
static int n_prev = 0;
static jlong down_time = 0;

// Unity may keep events a little while after nativeInjectEvent returns:
// free them a while later
#define KEEP_EVENTS 128
static jobject old_events[KEEP_EVENTS];
static int old_pos = 0;

static void retire(jobject ev) {
    if (old_events[old_pos]) jo_free_object(old_events[old_pos]);
    old_events[old_pos] = ev;
    old_pos = (old_pos + 1) % KEEP_EVENTS;
}

static jlong now_ms(void) {
    return (jlong)(sceKernelGetProcessTimeWide() / 1000);
}

static void send_motion(int action, int action_index, const touch_point *pts, int n) {
    jobject ev = jo_new_object("android/view/MotionEvent");
    jo_set_int(ev, "__action", action | (action_index << 8));
    jo_set_int(ev, "__count", n);
    for (int i = 0; i < n && i < MAX_POINTERS; i++) {
        char k[16];
        snprintf(k, sizeof(k), "__id%d", i);
        jo_set_int(ev, k, pts[i].id);
        snprintf(k, sizeof(k), "__x%d", i);
        jo_set_float(ev, k, pts[i].x);
        snprintf(k, sizeof(k), "__y%d", i);
        jo_set_float(ev, k, pts[i].y);
    }
    jo_set_int(ev, "__source", SOURCE_TOUCHSCREEN);
    jo_set_long(ev, "__time", now_ms());
    jo_set_long(ev, "__downtime", down_time);
    na_unity_inject_event(ev);
    retire(ev);
}

volatile int na_trace_request = 0;

static SceCtrlData last_pad;
static na_game_state game;
static uint32_t pad_buttons = 0; // of the frame before

static uint32_t read_buttons(void) {
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(0, &pad, 1) < 0) return 0;
    last_pad = pad;
    uint32_t b = pad.buttons;
    // L+R+DOWN: log every draw of the next frame and take a screenshot
    extern volatile int na_trace_request;
    static int trace_combo = 0;
    int combo = (b & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_DOWN)) ==
                (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_DOWN);
#ifndef NA_RELEASE
    if (combo && !trace_combo) na_trace_request = 1;
#endif
    trace_combo = combo;
    // L+R+UP: the scene's resolution, 960 > 720 > 640 > 960
    extern volatile int na_scene_change;
    static int size_combo = 0;
    int size = (b & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_UP)) ==
               (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_UP);
    if (size && !size_combo) na_scene_change = 1;
    size_combo = size;
    // L+R+SELECT is the watchdog's core dump combo: no touches for it
    if ((b & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT)) ==
        (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT))
        return 0;
    return b;
}

/*
 * Menus: the D-pad or the left stick goes from control to control (na_menu.c), with a
 * frame around the selected one, and Cross presses it (a finger held while Cross is
 * held). For anything that can't be reached that way there is a cursor, moved
 * with the right stick; it hides after 6 s. A touch hides both.
 */
static float cursor_x = SCREEN_W / 2, cursor_y = SCREEN_H / 2;
static uint64_t cursor_until = 0;

static void menu_cursor(uint32_t b, int touched) {
    float dx = 0, dy = 0;
    int sx = (int)last_pad.rx - 128, sy = (int)last_pad.ry - 128;
    if (sx > 24 || sx < -24) dx += sx / 10.0f;
    if (sy > 24 || sy < -24) dy += sy / 10.0f;
    uint64_t now = sceKernelGetProcessTimeWide();
    if (dx || dy || (cursor_until > now && (b & SCE_CTRL_CROSS))) cursor_until = now + 6000000;
    if (touched) cursor_until = 0;
    cursor_x += dx;
    cursor_y += dy;
    if (cursor_x < 0) cursor_x = 0;
    if (cursor_x > SCREEN_W - 1) cursor_x = SCREEN_W - 1;
    if (cursor_y < 0) cursor_y = 0;
    if (cursor_y > SCREEN_H - 1) cursor_y = SCREEN_H - 1;
}

static int frame_shown = 0, frame[4]; // read by the thread that draws

/*
 * Returns 1 and where to put the finger while Cross is held
 */
static int menu_controls(uint32_t b, int touched, float *x, float *y) {
    static int pad_used = 0, holding = 0;
    static uint32_t held = 0;
    static uint64_t next = 0;
    static float hold_x, hold_y;
    uint64_t now = sceKernelGetProcessTimeWide();
    menu_cursor(b, touched);
    int cursor = cursor_until > now;
    uint32_t d = b & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
    int sx = (int)last_pad.lx - 128, sy = (int)last_pad.ly - 128, ax = sx < 0 ? -sx : sx, ay = sy < 0 ? -sy : sy;
    if (!d && (ax > 64 || ay > 64))
        d = ax > ay ? (sx < 0 ? SCE_CTRL_LEFT : SCE_CTRL_RIGHT) : (sy < 0 ? SCE_CTRL_UP : SCE_CTRL_DOWN);
    if (touched || cursor) {
        if (touched) pad_used = 0;
        if (!d) na_menu_leave();
    }
    if (d && !holding) {
        pad_used = 1;
        cursor_until = 0;
        cursor = 0;
        if (d != held || now >= next) {
            next = now + (d != held ? 350000 : 130000);
            na_menu_move(d & SCE_CTRL_UP ? NA_MENU_UP : d & SCE_CTRL_DOWN ? NA_MENU_DOWN :
                         d & SCE_CTRL_LEFT ? NA_MENU_LEFT : NA_MENU_RIGHT);
        }
    }
    held = d;
    int cross = (b & SCE_CTRL_CROSS) != 0;
    if (cross && !cursor) pad_used = 1;
    int selected = na_menu_update(pad_used && !cursor && !holding);
    frame_shown = selected && !cursor && na_menu_frame(&frame[0], &frame[1], &frame[2], &frame[3]);
    if (!cross) holding = 0;
    else if (cursor) {
        holding = 1;
        hold_x = cursor_x;
        hold_y = cursor_y;
    } else if (!holding && !(pad_buttons & SCE_CTRL_CROSS)) holding = na_menu_tap_point(&hold_x, &hold_y);
    *x = hold_x;
    *y = hold_y;
    return holding;
}

/*
 * Select in a level shows or hides the on-screen buttons; botones_ocultos.txt keeps it
 */
static void hud_toggle(uint32_t pressed) {
    static int hide = -1;
    static const char *path = DATA_PATH "botones_ocultos.txt";
    if (hide < 0) hide = file_exists(path);
    if (pressed & SCE_CTRL_SELECT) {
        hide = !hide;
        if (hide) {
            FILE *f = fopen(path, "w");
            if (f) fclose(f);
        } else remove(path);
    }
    na_menu_hide_hud(hide);
}

// Called before each swap: draws the cursor or the frame while in use
void na_input_draw_cursor(void) {
    void na_gl_draw_frame(int x0, int y0, int x1, int y1);
    if (frame_shown) na_gl_draw_frame(frame[0], frame[1], frame[2], frame[3]);
    void na_gl_draw_cursor(int x, int y);
    if (cursor_until && sceKernelGetProcessTimeWide() < cursor_until)
        na_gl_draw_cursor((int)cursor_x, (int)cursor_y);
}

/*
 * Test: toques.txt has one "<swap> <x> <y> <frames>" per line, screen pixels: a
 * finger goes down there at that frame, for that many frames. Makes test runs repeatable.
 */
static int scripted_touch(float *x, float *y) {
    extern volatile int na_egl_swap_count;
    static struct { int swap; float x, y; int len; } taps[64];
    static int n = -1;
    if (n < 0) {
        n = 0;
        FILE *f = fopen(DATA_PATH "toques.txt", "r");
        if (f) {
            while (n < 64 && fscanf(f, "%d %f %f %d", &taps[n].swap, &taps[n].x, &taps[n].y, &taps[n].len) == 4) n++;
            fclose(f);
            l_info("[INPUT] toques.txt: %d touches", n);
        }
    }
    for (int i = 0; i < n; i++)
        if (na_egl_swap_count >= taps[i].swap && na_egl_swap_count < taps[i].swap + taps[i].len) {
            *x = taps[i].x;
            *y = taps[i].y;
            return 1;
        }
    return 0;
}

/*
 * Test: botones.txt has one "<swap> <buttons, hex> <right stick y> <frames>" per line
 */
static int scripted_ry = 0;
static uint32_t scripted_buttons(void) {
#ifndef NA_RELEASE
    extern volatile int na_egl_swap_count;
    static struct { int swap, len, ry; uint32_t b; } keys[64];
    static int n = -1;
    if (n < 0) {
        n = 0;
        FILE *f = fopen(DATA_PATH "botones.txt", "r");
        if (f) {
            while (n < 64 && fscanf(f, "%d %x %d %d", &keys[n].swap, (unsigned *)&keys[n].b, &keys[n].ry, &keys[n].len) == 4) n++;
            fclose(f);
        }
    }
    uint32_t b = 0;
    scripted_ry = 0;
    for (int i = 0; i < n; i++)
        if (na_egl_swap_count >= keys[i].swap && na_egl_swap_count < keys[i].swap + keys[i].len) {
            b |= keys[i].b;
            scripted_ry = keys[i].ry;
        }
    return b;
#else
    return 0;
#endif
}

static void add_finger(touch_point *now, int *n, int id, float x, float y) {
    if (*n >= MAX_POINTERS) return;
    now[*n].id = id;
    now[*n].x = x;
    now[*n].y = y;
    (*n)++;
}

/*
 * In a level: right stick aims, R shoots, D-pad or left stick walks, L or
 * Circle kicks, Square reloads, Triangle switches weapon, Cross uses doors.
 * Shooting, walking and kicking are fingers on the screen, like the game expects;
 * the aim stays right of the on-screen buttons so that shooting never hits one.
 */
#define AIM_MIN_X 300
static float aim_x = 700, aim_y = 300;
// The game aims the gun at a point. From the bottom edge, further down brings the point
// towards the player: steeper, for zombies on the floor nearby, as a finger would
static float aim_slide = 0;
// And from there, the point goes on down below the screen, up to the steepest angle the game allows (70 degrees)
#define AIM_BELOW 700
static float aim_below = 0;

static float stick(int v) { // dead zone, then finer near the center
    float d = (v - 128) / 127.0f;
    float a = d < 0 ? -d : d;
    if (a < 0.18f) return 0;
    a = (a - 0.18f) / 0.82f;
    return (d < 0 ? -1 : 1) * a * (0.35f + 0.65f * a);
}

static void play_controls(uint32_t b, touch_point *now, int *n) {
    uint32_t pressed = b & ~pad_buttons;
    uint64_t t = sceKernelGetProcessTimeWide();
    static uint64_t last_t = 0;
    float dt = last_t && t - last_t < 100000 ? (t - last_t) / 16667.0f : 1.0f;
    last_t = t;
    float dx = stick(last_pad.rx) * 9.0f * dt, dy = (stick(last_pad.ry) * 9.0f + scripted_ry) * dt;
    cursor_until = 0;
    if (dx || dy) {
        aim_x += dx;
        if (aim_below > 0 || (dy > 0 && aim_y > SCREEN_H - 11 && aim_slide > aim_x - AIM_MIN_X - 1)) {
            aim_below += dy * (1.5f + aim_below / 150.0f); // about the same angle each time
            dy = 0;
            if (aim_below < 0) aim_below = 0;
            if (aim_below > AIM_BELOW) aim_below = AIM_BELOW;
        }
        if (dy < 0 && aim_slide > 0) { // up again: first back the same way
            aim_slide += dy;
            dy = aim_slide < 0 ? aim_slide : 0;
        }
        aim_y += dy;
        if (aim_y > SCREEN_H - 10) aim_slide += aim_y - (SCREEN_H - 10);
        if (aim_x < AIM_MIN_X) aim_x = AIM_MIN_X;
        if (aim_x > SCREEN_W - 10) aim_x = SCREEN_W - 10;
        if (aim_y < 10) aim_y = 10;
        if (aim_y > SCREEN_H - 10) aim_y = SCREEN_H - 10;
        if (aim_slide > aim_x - AIM_MIN_X) aim_slide = aim_x - AIM_MIN_X;
        if (aim_slide < 0) aim_slide = 0;
        na_game_aim_hold(1, aim_x - aim_slide, aim_y + aim_below);
        na_game_aim(aim_x - aim_slide, aim_y + aim_below);
    } else if (*n > 0 && now[0].x > AIM_MIN_X) { // aimed by touch: go on from there
        aim_x = now[0].x;
        aim_y = now[0].y;
        aim_slide = aim_below = 0;
    }
    // The finger that shoots stays on the screen, clear of the buttons; the aim is the one of the stick
    na_game_aim_hold((b & SCE_CTRL_RTRIGGER) != 0, aim_x - aim_slide, aim_y + aim_below);
    if (b & SCE_CTRL_RTRIGGER) add_finger(now, n, 200, aim_x - aim_slide, aim_y);
    float lx = stick(last_pad.lx);
    if (game.can_move) {
        if ((b & SCE_CTRL_LEFT) || lx < -0.2f) add_finger(now, n, 202, 88, 468);
        else if ((b & SCE_CTRL_RIGHT) || lx > 0.2f) add_finger(now, n, 203, 210, 468);
    }
    if (game.can_kick && (b & (SCE_CTRL_LTRIGGER | SCE_CTRL_CIRCLE))) add_finger(now, n, 204, 88, 348);
    if (pressed & SCE_CTRL_SQUARE) na_game_press(NA_GAME_RELOAD);
    if (pressed & SCE_CTRL_TRIANGLE) na_game_press(NA_GAME_SWITCH);
    if (pressed & SCE_CTRL_CROSS) na_game_press(NA_GAME_USE);
}

static void poll_touch(void) {
    SceTouchData td;
    memset(&td, 0, sizeof(td));
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1) < 0) return;

    touch_point now[MAX_POINTERS];
    int n_now = 0;
    for (int i = 0; i < (int)td.reportNum && n_now < MAX_POINTERS; i++) {
        now[n_now].id = td.report[i].id & 0x7f;
        now[n_now].x = td.report[i].x * (float)SCREEN_W / 1920.0f;
        now[n_now].y = td.report[i].y * (float)SCREEN_H / 1088.0f;
        n_now++;
    }
    uint32_t b = read_buttons() | scripted_buttons();
    na_game_poll(&game);
    if (!game.playing) na_menu_credit();
    na_trophy_frame(game.playing);
    if (game.playing) {
        frame_shown = 0;
        na_menu_leave();
        hud_toggle(b & ~pad_buttons);
        play_controls(b, now, &n_now);
    } else {
        na_game_aim_hold(0, 0, 0);
        float x, y;
        if (menu_controls(b, td.reportNum > 0, &x, &y)) add_finger(now, &n_now, 200, x, y); // real ones are 0..127
    }
    pad_buttons = b;

    float sx, sy;
    if (n_now < MAX_POINTERS && scripted_touch(&sx, &sy)) {
        now[n_now].id = 201;
        now[n_now].x = sx;
        now[n_now].y = sy;
        n_now++;
    }

    // Lifted fingers: POINTER_UP (or UP for the last one), sent while the
    // pointer is still in the list, like Android
    touch_point cur[MAX_POINTERS];
    int n_cur = n_prev;
    memcpy(cur, prev, sizeof(prev));
    for (int p = 0; p < n_cur;) {
        int still = 0;
        for (int i = 0; i < n_now; i++)
            if (now[i].id == cur[p].id) still = 1;
        if (still) {
            p++;
            continue;
        }
        send_motion(n_cur == 1 ? ACTION_UP : ACTION_POINTER_UP, p, cur, n_cur);
        memmove(&cur[p], &cur[p + 1], sizeof(touch_point) * (n_cur - p - 1));
        n_cur--;
    }

    // New fingers: DOWN (first) or POINTER_DOWN
    for (int i = 0; i < n_now; i++) {
        int known = 0;
        for (int p = 0; p < n_cur; p++)
            if (cur[p].id == now[i].id) known = 1;
        if (known || n_cur >= MAX_POINTERS) continue;
        cur[n_cur++] = now[i];
        if (n_cur == 1) down_time = now_ms();
        send_motion(n_cur == 1 ? ACTION_DOWN : ACTION_POINTER_DOWN, n_cur - 1, cur, n_cur);
    }

    // Movement
    int moved = 0;
    for (int p = 0; p < n_cur; p++)
        for (int i = 0; i < n_now; i++)
            if (cur[p].id == now[i].id && (cur[p].x != now[i].x || cur[p].y != now[i].y)) {
                cur[p] = now[i];
                moved = 1;
            }
    if (moved) send_motion(ACTION_MOVE, 0, cur, n_cur);

    memcpy(prev, cur, sizeof(cur));
    n_prev = n_cur;
}

/*
 * Buttons -> KeyEvents. Only Android's Back (Unity's Escape): Start pauses a
 * level, Circle and Select go back in the menus. The rest is not sent, since
 * Unity would also press whatever menu button was touched last.
 */
static void send_key(int action, int keycode) {
    jobject ev = jo_new_object("android/view/KeyEvent");
    jo_set_int(ev, "__action", action);
    jo_set_int(ev, "__keycode", keycode);
    jo_set_int(ev, "__source", SOURCE_GAMEPAD | SOURCE_KEYBOARD);
    jo_set_long(ev, "__time", now_ms());
    jo_set_long(ev, "__downtime", now_ms());
    na_unity_inject_event(ev);
    retire(ev);
}

static void poll_buttons(void) {
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(0, &pad, 1) < 0) return;
    uint32_t back = SCE_CTRL_START | (game.playing ? 0 : SCE_CTRL_CIRCLE | SCE_CTRL_SELECT);
    static int down = 0;
    int now = ((pad.buttons | pad_buttons) & back) != 0;
    if (now != down && (now || down)) send_key(now ? 0 : 1, 4);
    down = now;
}

void na_input_poll(void) {
    poll_touch();
    poll_buttons();
}

/*
 * MotionEvent.obtain(event) / KeyEvent(event): Unity copies every event it
 * gets before queueing it; the copy is retired like our own events.
 */
int na_input_static_call(const char *cls, const char *name, const jvalue *args, int argc, jvalue *r) {
    int motion = strcmp(cls, "android/view/MotionEvent") == 0;
    int key = strcmp(cls, "android/view/KeyEvent") == 0;
    if ((!motion && !key) || argc != 1 || !jo_is_object(args[0].l)) return 0;
    if (strcmp(name, "obtain") != 0 && strcmp(name, "obtainNoHistory") != 0 && strcmp(name, "changeAction") != 0)
        return 0;
    r->l = jo_clone_object(args[0].l);
    retire(r->l);
    return 1;
}

/*
 * Getters Unity calls on our events (from jo_java_call)
 */
int na_input_event_call(const char *name, const char *sig, jobject self, const jvalue *args, int argc, jvalue *r) {
    const char *cls = jo_class_name(self);
    int motion = strcmp(cls, "android/view/MotionEvent") == 0;
    int key = strcmp(cls, "android/view/KeyEvent") == 0;
    if (!motion && !key) return 0;
    int idx = (argc >= 1 && sig[1] == 'I') ? args[0].i : 0;
    char k[16];

    if (!strcmp(name, "getAction")) r->i = jo_get_int(self, "__action");
    else if (!strcmp(name, "getActionMasked")) r->i = jo_get_int(self, "__action") & 0xff;
    else if (!strcmp(name, "getActionIndex")) r->i = (jo_get_int(self, "__action") >> 8) & 0xff;
    else if (!strcmp(name, "getPointerCount")) r->i = motion ? jo_get_int(self, "__count") : 0;
    else if (!strcmp(name, "getPointerId")) {
        snprintf(k, sizeof(k), "__id%d", idx);
        r->i = jo_get_int(self, k);
    } else if (!strcmp(name, "findPointerIndex")) {
        r->i = -1;
        for (int i = 0; i < jo_get_int(self, "__count"); i++) {
            snprintf(k, sizeof(k), "__id%d", i);
            if (jo_get_int(self, k) == args[0].i) r->i = i;
        }
    } else if (!strcmp(name, "getX") || !strcmp(name, "getRawX")) {
        snprintf(k, sizeof(k), "__x%d", idx);
        r->f = jo_get_float(self, k);
    } else if (!strcmp(name, "getY") || !strcmp(name, "getRawY")) {
        snprintf(k, sizeof(k), "__y%d", idx);
        r->f = jo_get_float(self, k);
    } else if (!strcmp(name, "getAxisValue")) {
        int axis = args[0].i;
        int i = argc >= 2 ? args[1].i : 0;
        snprintf(k, sizeof(k), axis == 1 ? "__y%d" : "__x%d", i);
        r->f = (axis == 0 || axis == 1) ? jo_get_float(self, k) : 0.0f;
    } else if (!strcmp(name, "getPressure") || !strcmp(name, "getSize")) r->f = 1.0f;
    else if (!strcmp(name, "getTouchMajor") || !strcmp(name, "getTouchMinor")) r->f = 10.0f;
    else if (!strcmp(name, "getToolType")) r->i = 1; // TOOL_TYPE_FINGER
    else if (!strcmp(name, "getSource")) r->i = jo_get_int(self, "__source");
    else if (!strcmp(name, "getDeviceId")) r->i = motion ? 1 : 2;
    else if (!strcmp(name, "getEventTime")) r->j = jo_get_long(self, "__time");
    else if (!strcmp(name, "getEventTimeNano")) r->j = jo_get_long(self, "__time") * 1000000LL;
    else if (!strcmp(name, "getDownTime")) r->j = jo_get_long(self, "__downtime");
    else if (!strcmp(name, "getKeyCode")) r->i = jo_get_int(self, "__keycode");
    else if (!strcmp(name, "getScanCode")) r->i = 0;
    else if (!strcmp(name, "getUnicodeChar")) r->i = 0;
    else if (!strcmp(name, "getDevice")) {
        static jobject device = NULL;
        if (!device) device = jo_new_object("android/view/InputDevice");
        r->l = device;
    }
    else if (!strcmp(name, "isFromSource")) r->z = (jo_get_int(self, "__source") & args[0].i) == args[0].i;
    else if (!strcmp(name, "recycle")) { /* retired with the others */ }
    else if (!strcmp(name, "getRepeatCount") || !strcmp(name, "getMetaState") || !strcmp(name, "getFlags") ||
             !strcmp(name, "getHistorySize") || !strcmp(name, "getButtonState") || !strcmp(name, "getEdgeFlags") ||
             !strcmp(name, "getModifiers") || !strcmp(name, "getDisplayId"))
        r->i = 0;
    else if (!strcmp(name, "getOrientation") || !strcmp(name, "getHistoricalX") || !strcmp(name, "getHistoricalY"))
        r->f = 0.0f;
    else
        return 0;
    return 1;
}
