/*
 * Copyright (C) 2022-2024 Volodymyr Atamanenko
 * Copyright (C) 2026      Vita port contributors
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include "utils/glutil.h"

#include "utils/utils.h"
#include "utils/dialog.h"
#include "utils/logger.h"

#include <stdio.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>

void na_gles3_init(void);
void na_mem_reserve_init(void); // reimpl/mem.c
extern char vgl_shader_cache_path[256]; // vitaGL, custom_shaders.c
int gl_no_shaders = 0;                  // see gl_preload()

void gl_preload() {
    // Unity binds attributes by name (in_POSITION0, ...) before linking
    vglSetSemanticBindingMode(VGL_MODE_POSTPONED);
    // For trying the start-up without Sony's shader compiler (nothing is drawn)
    if (file_exists(DATA_PATH "sin_shaders.txt")) {
        l_warn("sin_shaders.txt: going on without libshacccg.suprx, nothing will be drawn.");
        gl_no_shaders = 1;
        return;
    }
    if (!file_exists("ur0:/data/libshacccg.suprx")
        && !file_exists("ur0:/data/external/libshacccg.suprx")) {
        fatal_error("Error: libshacccg.suprx is not installed. "
                    "Google \"ShaRKBR33D\" for quick installation.");
    }
}

static void log_free_memory(const char *when) {
    SceKernelFreeMemorySizeInfo info;
    memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    int r = sceKernelGetFreeMemorySize(&info);
    l_info("[MEM] %s: free user %d KB, cdram %d KB, phycont %d KB (0x%x)", when,
           info.size_user / 1024, info.size_cdram / 1024, info.size_phycont / 1024, r);
}

void gl_init() {
    // No MSAA: Unity renders into its own FBOs and blits to the screen.
    log_free_memory("before vglInit");
    extern int na_scene_w, na_scene_h, na_scene_change_at, na_scene_auto, na_direct; // na_gles3.c
    FILE *f = fopen(DATA_PATH "resolucion.txt", "r");
    if (f) {
        int w = 0;
        if (fscanf(f, "%d %d", &w, &na_scene_change_at) >= 1 && (w == 960 || w == 720 || w == 640)) {
            na_scene_w = w;
            na_scene_auto = 0;
            na_scene_h = w == 960 ? 544 : w == 720 ? 408 : 368;
        }
        fclose(f);
    }
    if (file_exists(DATA_PATH "sin_auto_resolucion.txt")) na_scene_auto = 0;
    na_direct = !file_exists(DATA_PATH "sin_directo.txt");
    l_info("[GL] scene %dx%d, %s", na_scene_w, na_scene_h, na_direct ? "straight to the screen" : "with the second texture");
    l_info("[GL] size of the scene %s", na_scene_auto ? "by itself" : "fixed");
    na_mem_reserve_init();
    // vitaGL's buffer for each frame's vertices is 32 MB unless told otherwise. The log says
    // how much the game uses; what doesn't fit is asked for apart, so a small one is safe.
    if (!file_exists(DATA_PATH "sin_reserva.txt")) vglSetCircularPoolSize(6 * 1024 * 1024);
    vglInitExtended(0, 960, 544, 8 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    log_free_memory("after vglInit");
    // vitaGL names its shader cache after the title id the system reports, which
    // came back without its terminating zero in Vita3K (garbage in the path)
    snprintf(vgl_shader_cache_path, sizeof(vgl_shader_cache_path), "ux0:data/shader_cache/%s", TITLE_ID);
    sceIoMkdir(vgl_shader_cache_path, 0777);
    na_gles3_init();
}

void gl_swap() {
    vglSwapBuffers(GL_FALSE);
}
