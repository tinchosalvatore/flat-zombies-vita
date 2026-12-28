#ifndef NA_MENU_H
#define NA_MENU_H

/*
 * Menus without touching: the D-pad goes from one of the game's controls to the
 * next (its buttons, toggles, sliders, lists), see na_menu.c. Main thread only.
 */
typedef enum { NA_MENU_UP, NA_MENU_DOWN, NA_MENU_LEFT, NA_MENU_RIGHT } na_menu_dir;

void na_menu_look_up(void);                    // once, when IL2CPP runs
void na_menu_move(na_menu_dir dir);
void na_menu_leave(void);                      // forget the selection (touched, or a level runs)
int na_menu_update(int want);                  // every frame; want: select something if nothing is
int na_menu_tap_point(float *x, float *y);     // where a finger presses the selected control
int na_menu_frame(int *x0, int *y0, int *x1, int *y1); // its outline, for drawing

void na_menu_credit(void);                     // every frame: who made the port, next to the game's version
void na_menu_hide_hud(int hide);               // the level's on-screen buttons; they keep working

#endif
