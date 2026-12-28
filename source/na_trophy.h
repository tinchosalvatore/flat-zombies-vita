#ifndef NA_TROPHY_H
#define NA_TROPHY_H

/*
 * Trophies (source/trofeos.def) through the system's own library. They need the NoTrpDrm plugin, which lets
 * an app that Sony did not sign have its own pack; without it the game runs the same and what is
 * earned is kept, and given once the plugin is there. See na_trophy.c.
 */
void na_trophy_load(void);           // before vitaGL takes the memory
void na_trophy_setup(void);          // with a display: the system's dialog, the first time
void na_trophy_hooks(void);          // once, when the game's code can be hooked
void na_trophy_look_up(void);        // once, when IL2CPP runs
void na_trophy_frame(int playing);   // every frame, main thread
void na_trophy_new_level(void);      // forget what was done in the level: it was lost or left
void na_trophy_player(void *player); // the player of the scene, when it changes

#endif
