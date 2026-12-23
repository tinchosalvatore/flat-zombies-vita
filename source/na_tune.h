#ifndef NA_TUNE_H
#define NA_TUNE_H
#include <stdint.h>
// Changes to the game's own settings for the Vita's processor, see na_tune.c
void na_tune_early(void);                 // before the libraries run
void na_tune_start(void);                 // once the game runs
void na_tune_frame(void);                 // main thread, before each frame
void na_tune_report(int frames);
__attribute__((pcs("aapcs"))) void na_sincosf(float x, float *s, float *c);
#endif
