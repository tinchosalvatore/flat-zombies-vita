#ifndef NA_STATS_H
#define NA_STATS_H
#include <stdint.h>
// Per-frame counters for the hitch log (main.c): what a slow frame spent its time on
typedef struct {
    uint32_t tex_us, tex_n;     // texture uploads
    uint32_t link_us, link_n;   // shader program links
    uint32_t read_us, read_kb;  // file reads
    uint32_t swap_us;           // eglSwapBuffers
    uint32_t finish_us;         // fence waits (glFinish)
    uint32_t draws, gl_us;      // draw calls and the time in them
    uint32_t gc_us, gc_n;       // threads stopped by the garbage collector
    uint32_t fence_age;         // frames between the last fence waited for and now
    uint32_t wait_us;           // main thread inside blocking calls (swap included)
} na_frame_stats;
typedef struct { uint32_t indices, mapped, flushed; } na_geom_stats; // until the next report
#ifndef NA_RELEASE
extern volatile na_geom_stats na_geom;
#define NA_GEOM(field, v) (na_geom.field += (v))
#else
#define NA_GEOM(field, v) ((void)0)
#endif
extern volatile na_frame_stats na_stats;
// medir.txt: timers, samples and the reports every 300 frames. Without it the game runs with none of that: a report took some 30 ms.
extern int na_measure;
extern int na_main_thread; // its SceUID, for wait_us
#endif
