#ifndef NA_SAMPLE_H
#define NA_SAMPLE_H
#include <stdint.h>
// Where the main and render threads are, every few ms of the slow frames: na_sample.c
void na_sample_start(void);
void na_sample_render_thread(void); // called by the thread that draws
extern volatile uint32_t na_sample_frame_us; // how long the last frame took
extern volatile uint32_t na_sample_frame;
extern volatile int na_sample_render_tid;
extern volatile uintptr_t na_sample_stage, na_sample_stage_sp; // main loop stage running, 0 none
#endif
