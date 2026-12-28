#ifndef NA_GAME_H
#define NA_GAME_H

/*
 * What the port needs to know of the game itself (Flat Zombies 2.0.8), read
 * through the IL2CPP API by name. Main thread only, between frames.
 */
typedef struct {
    int playing;    // a level is running: player alive, not paused
    int can_move;   // the move buttons are on screen (not in Defense)
    int can_kick;
} na_game_state;

float na_game_time(void); // Unity's clock, seconds, without its time scale
void na_game_poll(na_game_state *st);
void na_game_aim(float x, float y);
void na_game_aim_hold(int on, float x, float y); // while on, any finger aims at that point (it may be off the screen)
void na_game_hooks(void); // points the weapon at a screen pixel, without shooting

typedef enum { NA_GAME_RELOAD, NA_GAME_SWITCH, NA_GAME_USE } na_game_action;
void na_game_press(na_game_action a); // presses the on-screen button, if it is there

/*
 * For na_menu.c: IL2CPP by name, and Unity objects
 */
#include <stddef.h>
void *na_game_class(const char *ns, const char *name);
size_t na_game_offset(void *cls, const char *field);
void *na_game_alive(void *object);             // NULL if it was destroyed
void *na_game_field(void *object, size_t offset); // likewise
int na_game_shown(void *component);
void *na_game_call(void *method, void *object, void *a, void *b); // through il2cpp_runtime_invoke
void na_game_hud(void *buttons[6]);            // the level's on-screen buttons but "use" (a door is near)

#endif
