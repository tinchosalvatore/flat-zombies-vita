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
void na_game_aim(float x, float y); // points the weapon at a screen pixel, without shooting

typedef enum { NA_GAME_RELOAD, NA_GAME_SWITCH, NA_GAME_USE } na_game_action;
void na_game_press(na_game_action a); // presses the on-screen button, if it is there

#endif
