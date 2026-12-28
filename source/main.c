/*
 * Copyright (C) 2026 Vita port contributors
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

/**
 * @file  main.c
 * @brief Flat Zombies 2.0.8 (Unity 6, IL2CPP) loader for the PS Vita.
 *
 * Data layout on the Vita (DATA_PATH = ux0:data/flatzombies/):
 *   base.apk               the game's APK (Unity reads its assets from it)
 *   lib/libunity.so        lib/armeabi-v7a/libunity.so from the APK
 *   lib/libil2cpp.so       lib/armeabi-v7a/libil2cpp.so from the APK
 *   lib/libxlua.so         lib/armeabi-v7a/libxlua.so from the APK
 *   log.txt                written by the loader
 */

#include <string.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>

#include <vitaGL.h>
#include <kubridge.h>
#include <falso_jni/FalsoJNI.h>

#include "jni_objects.h"
#include "na_egl.h"
#include "na_input.h"
#include "na_looper.h"
#include "na_suspend.h"
#include "na_dump.h"
#include "na_prof.h"
#include "na_sync.h"
#include "na_sample.h"
#include "na_tune.h"
#include "na_count.h"
#include "na_game.h"
#include "na_gcpark.h"
#include "na_threads.h"
#include "na_stats.h"
volatile na_frame_stats na_stats;
int na_main_thread = 0;
int na_measure = 0;

void na_java_tick(void); // na_java.c
void na_gl_log_memory(void); // na_gles3.c
#include "na_unity.h"
#include "utils/dialog.h"
#include "utils/glutil.h"
#include "utils/init.h"
#include "utils/logger.h"
#include "utils/utils.h"
#include "reimpl/controls.h"
#include "na_trophy.h"

// Unity's heap and il2cpp's GC heap come from newlib. The app gets ~365 MB in
// extended mode (ATTRIBUTE2=12); outside the heap the libraries need ~58 MB,
// plus a 41 MB temporary buffer while libil2cpp.so is read, plus stacks and
// vitaGL. 300 MB left too little for loading: with 248 MB, 16 MB were free at the
// worst moment (libil2cpp.so and its copy), so 258 MB leaves 6. After loading
// vitaGL takes all but 8 MB of what is left (glutil.c).
int _newlib_heap_size_user = 258 * 1024 * 1024;

#ifdef USE_SCELIBC_IO
int sceLibcHeapSize = 4 * 1024 * 1024;
#endif

// The main thread runs Unity's player loop: give it a big stack
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;

/*
 * Watchdog: when nothing is logged and no frame finishes for 30 s, write a
 * line and crash on purpose. The Vita then writes a core dump with every
 * thread's registers, which shows where the game hangs.
 */
extern volatile uint64_t log_last_activity_us;
static volatile uint64_t last_frame_us = 0;

static int watchdog_thread(SceSize args, void *argp) {
    while (1) {
        sceKernelDelayThread(1000 * 1000);
        log_flush();
        // read the last activity first: a frame finishing in between must not
        // look like one far in the future (that underflowed into a false alarm)
        static uint64_t seen = 0;
        static int stuck_s = 0; // counted here, not with the clock: the console may have been asleep
        uint64_t last = log_last_activity_us > last_frame_us ? log_last_activity_us : last_frame_us;
        stuck_s = last == seen ? stuck_s + 1 : 0;
        seen = last;
        static int ticks = 0;
        if (na_measure && ++ticks % 10 == 0) { // every 10 s, also while stuck (doesn't count as progress)
            uint64_t saved = log_last_activity_us;
            na_gl_log_memory();
            log_last_activity_us = saved;
        }
        // L + R + SELECT held for 3 s: a core dump on request (shows where every thread is)
        static int combo_s = 0;
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        int combo = (pad.buttons & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT)) ==
                    (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_SELECT);
        combo_s = combo ? combo_s + 1 : 0;
        if (combo_s >= 3 || (last && stuck_s >= 45)) {
            if (combo_s >= 3) l_fatal("L+R+SELECT: crashing on purpose for a core dump.");
            else l_fatal("Watchdog: no progress for 45 s, crashing on purpose for a core dump.");
            na_gl_log_memory();
            na_threads_report();
            sceKernelDelayThread(200 * 1000);
            log_flush();
            kuKernelReleaseAbortHandler(); // a real crash, not one for a SIGSEGV handler
            *(volatile int *)0 = 0;
        }
    }
    return 0;
}

int main() {
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir(DATA_PATH, 0777);
    sceIoMkdir(DATA_PATH "files", 0777);
    sceIoMkdir(DATA_PATH "cache", 0777);
    sceIoMkdir(DATA_PATH "external", 0777);
    sceIoMkdir("ux0:data/shader_cache", 0777);
    // The shader cache (vitaGL's pack, failures included) is only valid for one
    // version of the shader translation: start over when it changes
    {
        static const char version[] = "translator-2";
        char old[32] = "";
        SceUID f = sceIoOpen(DATA_PATH "shader_cache_version.txt", SCE_O_RDONLY, 0);
        if (f >= 0) {
            sceIoRead(f, old, sizeof(old) - 1);
            sceIoClose(f);
        }
        if (strcmp(old, version) != 0) {
            sceIoRemove("ux0:data/shader_cache/" TITLE_ID ".pack");
            f = sceIoOpen(DATA_PATH "shader_cache_version.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
            if (f >= 0) {
                sceIoWrite(f, version, strlen(version));
                sceIoClose(f);
            }
        }
    }
    na_measure = file_exists(DATA_PATH "medir.txt");
    l_info("Flat Zombies loader starting (built " __DATE__ " " __TIME__ ")%s.", na_measure ? ", measuring" : "");

    if (!file_exists(DATA_PATH "base.apk"))
        fatal_error("Missing game file:\n%sbase.apk\n\nCopy the game's APK there (renamed to base.apk).", DATA_PATH);

    na_sync_init();
    soloader_init_all();
    na_suspend_probe();
    jni_objects_install();
    l_info("Loader initialized.");

    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);

    na_trophy_load();
    gl_init();
    l_info("vitaGL initialized.");
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    vglSwapBuffers(GL_FALSE);
    na_trophy_setup();

#ifndef NA_RELEASE
    SceUID wd = sceKernelCreateThread("watchdog", watchdog_thread, 0x10000100 + 10, 0x4000, 0, 0, NULL);
    if (wd >= 0) sceKernelStartThread(wd, 0, NULL);
#else
    (void)watchdog_thread;
#endif

    na_thread_register("main", (void *)main);
    na_unity_start();

    na_main_thread = sceKernelGetThreadId();
    na_count_this_thread(0);
    int frame = 0;
    while (1) {
        uint64_t frame_t0 = sceKernelGetProcessTimeWide();
        (void)frame_t0;
        na_input_poll();
        na_looper_tick_main();
        na_java_tick();
        int swaps_before = na_egl_swap_count;
        na_gc_stress(frame);
        na_gc_frame();
        if (frame == 200) na_dump_classes();
        if (frame == 250 && na_measure) na_prof_hook_stages();
        if (frame == 255) na_tune_start();
        if (frame == 260 && na_measure) na_sync_bench();
        if (frame == 270) na_sample_start();
        uint64_t port_us = sceKernelGetProcessTimeWide() - frame_t0;
        (void)port_us;
        na_tune_frame();
        int r = na_unity_frame();
#ifndef NA_RELEASE
        if (frame < 5 || (na_measure && frame % 600 == 0))
        {
            // speed of the last 600 frames, and what the port itself took of them
            static uint64_t t600 = 0;
            uint64_t t = sceKernelGetProcessTimeWide();
            l_info("Frame %d (nativeRender %d, swaps %d): %.1f fps",
                   frame, r, na_egl_swap_count, t600 && frame >= 600 ? 600.0e6 / (double)(t - t600) : 0.0);
            t600 = t;
            na_gl_log_memory();
        }
#endif
        // Unity skips the swap while it has nothing to show: keep the display alive
        if (na_egl_swap_count == swaps_before)
            sceKernelDelayThread(1000);
        if (frame == 0)
            sceIoRemove(DATA_PATH "sound_probe.txt"); // sound setup went fine (see dynlib.c)
        frame++;
        if (frame == 5) log_sync = 0; // started: buffer the log from here on
#ifndef NA_RELEASE
        uint64_t now_us = sceKernelGetProcessTimeWide();
        // Hitches: frames over 50 ms, with what they spent their time on
        static int hitches = 0;
        uint32_t ft = last_frame_us ? (uint32_t)((now_us - last_frame_us) / 1000) : 0;
        if (na_measure && ft > 50 && frame > 300 && hitches < 300) {
            hitches++;
            l_info("[HITCH] frame %d: %u ms (textures %u in %u ms, shaders %u in %u ms, reads %u KB in %u ms, "
                   "swap %u ms, fence waits %u ms)", frame, ft, na_stats.tex_n, na_stats.tex_us / 1000,
                   na_stats.link_n, na_stats.link_us / 1000, na_stats.read_kb, na_stats.read_us / 1000,
                   na_stats.swap_us / 1000, na_stats.finish_us / 1000);
        }
        na_sample_frame_us = last_frame_us ? (uint32_t)(now_us - last_frame_us) : 0;
        na_sample_frame = frame;
        last_frame_us = now_us;
#endif
#ifndef NA_RELEASE
        // Average and worst frame: the port's work without the wait for the display
        static uint64_t work_sum = 0, gl_sum = 0, gc_sum = 0, t_start = 0, port_sum = 0, fence_sum = 0, swap_sum = 0;
        static uint32_t work_max = 0, gc_max = 0, draw_sum = 0, gc_count = 0, n = 0, over = 0;
        uint32_t work = (uint32_t)(sceKernelGetProcessTimeWide() - frame_t0) - na_stats.wait_us;
        if (!t_start) t_start = frame_t0;
        work_sum += work; gl_sum += na_stats.gl_us; gc_sum += na_stats.gc_us;
        port_sum += port_us; fence_sum += na_stats.finish_us; swap_sum += na_stats.swap_us;
        draw_sum += na_stats.draws; gc_count += na_stats.gc_n;
        if (work > work_max) work_max = work;
        if (na_stats.gc_us > gc_max) gc_max = na_stats.gc_us;
        if (work > 16667) over++;
        if (++n == 300 && !na_measure) n = 0;
        else if (n == 300) {
            uint32_t total = (uint32_t)((sceKernelGetProcessTimeWide() - t_start) / 1000);
            l_info("[PERF] frame %d: %u fps; work %u us average, %u us worst, %u of 300 over 16.7 ms; %u draws in %u us; input and looper %u us, fences %u us, swap %u us; "
                   "gc %u times, %u us in all, %u us worst", frame, total ? 300000 / total : 0, (unsigned)(work_sum / n),
                   (unsigned)work_max, (unsigned)over, (unsigned)(draw_sum / n), (unsigned)(gl_sum / n),
                   (unsigned)(port_sum / n), (unsigned)(fence_sum / n), (unsigned)(swap_sum / n),
                   (unsigned)gc_count, (unsigned)gc_sum, (unsigned)gc_max);
            l_info("[PERF] fence waited for: %u frames old", na_stats.fence_age);
            na_log_cpu(n);
            na_prof_report(n);
            na_count_report(n);
            na_tune_report(n);
            static float last_game = 0;
            float game = na_game_time();
            l_info("[PERF] game clock: %d ms in %u ms", (int)((game - last_game) * 1000), total);
            last_game = game;
            work_sum = gl_sum = gc_sum = t_start = port_sum = fence_sum = swap_sum = 0;
            work_max = gc_max = draw_sum = gc_count = n = over = 0;
        }
#endif
        memset((void *)&na_stats, 0, sizeof(na_stats));
    }

    sceKernelExitDeleteThread(0);
}

// Input is not wired up yet (see docs/ninja-arashi/NOTES.md); the boilerplate thread is unused.
void controls_handler_key(int32_t keycode, ControlsAction action) {}
void controls_handler_touch(int32_t id, float x, float y, ControlsAction action) {}
void controls_handler_analog(ControlsStickId which, float x, float y, ControlsAction action) {}
