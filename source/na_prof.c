#include "na_prof.h"
#include "na_modules.h"
#include "na_sample.h"
#include "na_stats.h"
#include "utils/logger.h"
#include "utils/utils.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdlib.h>
#include <string.h>

#ifndef NA_RELEASE
#define SLOTS 1024
typedef struct { void *method; uint32_t n; uint64_t self_us; } entry;
static entry table[SLOTS];
static uint64_t children_us = 0, total_us = 0;
static int depth = 0;
static void *(*real_invoke)(void *, void *, void **, void **);

static void *invoke_na(void *method, void *obj, void **params, void **exc) {
    if (sceKernelGetThreadId() != na_main_thread) return real_invoke(method, obj, params, exc);
    uint64_t outer = children_us, t0 = sceKernelGetProcessTimeWide();
    children_us = 0;
    depth++;
    void *r = real_invoke(method, obj, params, exc);
    depth--;
    uint64_t t = sceKernelGetProcessTimeWide() - t0;
    if (!depth) total_us += t;
    for (uint32_t i = ((uintptr_t)method >> 3) % SLOTS, k = 0; k < 32; k++, i = (i + 1) % SLOTS) {
        if (table[i].method && table[i].method != method) continue;
        table[i].method = method;
        table[i].n++;
        table[i].self_us += t > children_us ? t - children_us : 0;
        break;
    }
    children_us = outer + t;
    return r;
}

void *na_prof_intercept(const char *symbol) {
    if (!na_measure || strcmp(symbol, "il2cpp_runtime_invoke") != 0) return NULL;
    real_invoke = (void *)na_module_symbol(NA_LIB_IL2CPP, symbol);
    return real_invoke ? (void *)invoke_na : NULL;
}

/*
 * The stages of Unity's main loop (physics, animation, rendering, ...).
 * PlayerLoop.GetCurrentPlayerLoopInternal lists them; updateFunction points at the
 * native function pointer, which is replaced by a timed call.
 */
#define MAX_STAGES 192
typedef struct { void *type, *managed; void (**native)(void); void *condition; int children; } loop_system;
static struct { void (*real)(void); char name[48]; uint64_t us, cpu; uint32_t n, worst, watch; } stages[MAX_STAGES];
static int n_stages = 0;

static uint64_t my_cpu(void) {
    SceKernelThreadInfo info;
    info.size = sizeof(info);
    return sceKernelGetThreadInfo(sceKernelGetThreadId(), &info) < 0 ? 0 : (uint64_t)info.runClocks;
}

static void run_stage(int i) {
    // Rendering: also how much of it the thread really ran (the rest it waited)
    uint64_t c0 = stages[i].watch ? my_cpu() : 0;
    uint64_t t0 = sceKernelGetProcessTimeWide();
    na_sample_stage_sp = (uintptr_t)__builtin_frame_address(0);
    na_sample_stage = (uintptr_t)stages[i].real;
    stages[i].real();
    na_sample_stage = 0;
    if (stages[i].watch) stages[i].cpu += my_cpu() - c0;
    uint32_t t = (uint32_t)(sceKernelGetProcessTimeWide() - t0);
    stages[i].us += t;
    stages[i].n++;
    if (t > stages[i].worst) stages[i].worst = t;
}
#define T1(i) static void stage_##i(void) { run_stage(0x##i); }
#define T16(h) T1(h##0) T1(h##1) T1(h##2) T1(h##3) T1(h##4) T1(h##5) T1(h##6) T1(h##7) \
               T1(h##8) T1(h##9) T1(h##a) T1(h##b) T1(h##c) T1(h##d) T1(h##e) T1(h##f)
T16(0) T16(1) T16(2) T16(3) T16(4) T16(5) T16(6) T16(7) T16(8) T16(9) T16(a) T16(b)
#define N16(h) stage_##h##0, stage_##h##1, stage_##h##2, stage_##h##3, stage_##h##4, stage_##h##5, stage_##h##6, stage_##h##7, \
               stage_##h##8, stage_##h##9, stage_##h##a, stage_##h##b, stage_##h##c, stage_##h##d, stage_##h##e, stage_##h##f
static void (*const thunks[MAX_STAGES])(void) = { N16(0), N16(1), N16(2), N16(3), N16(4), N16(5), N16(6), N16(7),
                                                  N16(8), N16(9), N16(a), N16(b) };

void na_prof_hook_stages(void) {
#define API(v, name) (v) = (void *)na_module_symbol(NA_LIB_IL2CPP, name)
    void *(*domain_get)(void), **(*assemblies)(void *, size_t *), *(*image)(void *);
    void *(*from_name)(void *, const char *, const char *), *(*get_method)(void *, const char *, int);
    void *(*from_type)(void *);
    const char *(*class_name)(void *);
    API(domain_get, "il2cpp_domain_get");
    API(assemblies, "il2cpp_domain_get_assemblies");
    API(image, "il2cpp_assembly_get_image");
    API(from_name, "il2cpp_class_from_name");
    API(get_method, "il2cpp_class_get_method_from_name");
    API(from_type, "il2cpp_class_from_system_type");
    API(class_name, "il2cpp_class_get_name");
    size_t n = 0;
    void **as = assemblies(domain_get(), &n), *c = NULL;
    for (size_t i = 0; i < n && !c; i++) c = from_name(image(as[i]), "UnityEngine.LowLevel", "PlayerLoop");
    void *m = c ? get_method(c, "GetCurrentPlayerLoopInternal", 0) : NULL;
    void *exc = NULL, *array = m ? real_invoke(m, NULL, NULL, &exc) : NULL;
    if (!array) {
        l_warn("[PROF] no player loop");
        return;
    }
    int count = *(int *)((uint8_t *)array + 12);
    loop_system *s = (loop_system *)((uint8_t *)array + 16);
    for (int i = 0; i < count && n_stages < MAX_STAGES; i++) {
        if (!s[i].native || !*s[i].native) continue;
        if (!na_module_for_addr((uintptr_t)*s[i].native)) continue;
        stages[n_stages].real = *s[i].native;
        if (s[i].type) strncpy(stages[n_stages].name, class_name(from_type(s[i].type)), sizeof(stages[0].name) - 1);
        stages[n_stages].watch = strcmp(stages[n_stages].name, "FinishFrameRendering") == 0;
        *s[i].native = thunks[n_stages++];
    }
    l_info("[PROF] %d engine stages of %d entries timed", n_stages, count);
}

/*
 * GL calls. Any signature: the thunk notes the time, puts its own return
 * address in place of the caller's and jumps to the real function, so stack arguments stay
 * where they were. Main thread only (the only one that draws).
 */
#define MAX_GL 512
static struct { void *real; const char *name; uint64_t us; uint32_t n; } gl[MAX_GL];
static int n_gl = 0;
__attribute__((used)) void *na_gl_real[MAX_GL];
__attribute__((used)) volatile int na_gl_timing = 0; // off: the thunk only jumps on
volatile na_geom_stats na_geom;
static struct { uintptr_t back; uint64_t t0; int i; } gl_stack[16];
static int gl_depth = 0;

// Time spent by the engine between two GL calls, by the pair of calls
#define MAX_GAPS 1024
static struct { int pair; uint64_t us; uint32_t n; } gaps[MAX_GAPS];
static uint64_t last_leave = 0;
static int last_gl = -1;

static void note_gap(int next, uint64_t t) {
    if (last_gl < 0 || t - last_leave < 2) return;
    int pair = last_gl * MAX_GL + next + 1;
    for (uint32_t i = (uint32_t)(pair * 2654435761u) % MAX_GAPS, k = 0; k < 64; k++, i = (i + 1) % MAX_GAPS) {
        if (gaps[i].pair && gaps[i].pair != pair) continue;
        gaps[i].pair = pair;
        gaps[i].us += t - last_leave;
        gaps[i].n++;
        return;
    }
}

__attribute__((used)) static void *gl_enter(int i, uintptr_t back) {
    note_gap(i, sceKernelGetProcessTimeWide());
    gl_stack[gl_depth].back = back;
    gl_stack[gl_depth].i = i;
    gl_stack[gl_depth++].t0 = sceKernelGetProcessTimeWide();
    return gl[i].real;
}
__attribute__((used)) static uintptr_t gl_leave(void) {
    uint64_t t = sceKernelGetProcessTimeWide();
    gl_depth--;
    int i = gl_stack[gl_depth].i;
    gl[i].us += t - gl_stack[gl_depth].t0;
    gl[i].n++;
    last_gl = i;
    last_leave = t;
    return gl_stack[gl_depth].back;
}
extern uint32_t na_gl_thunks[];
__asm__(".text\n.arm\n.align 3\n"
        "na_gl_thunks:\n"
        ".set k, 0\n.rept 512\n movw r12, #k\n b 1f\n.set k, k+1\n.endr\n"
        "1: push {r0}\n ldr r0, =na_gl_timing\n ldr r0, [r0]\n cmp r0, #0\n bne 3f\n"
        " ldr r0, =na_gl_real\n ldr r12, [r0, r12, lsl #2]\n pop {r0}\n bx r12\n"
        "3: pop {r0}\n push {r0-r3, r12, lr}\n mov r0, r12\n mov r1, lr\n bl gl_enter\n"
        " str r0, [sp, #16]\n pop {r0-r3, r12, lr}\n adr lr, 2f\n bx r12\n"
        "2: push {r0-r3}\n bl gl_leave\n mov r12, r0\n pop {r0-r3}\n bx r12\n.ltorg\n");

void *na_prof_gl(const char *name, void *func) {
    if (!func || !na_measure) return func;
    for (int i = 0; i < n_gl; i++)
        if (gl[i].real == func) return (uint8_t *)na_gl_thunks + i * 8;
    if (n_gl == MAX_GL) return func;
    gl[n_gl].real = na_gl_real[n_gl] = func;
    gl[n_gl].name = strdup(name);
    return (uint8_t *)na_gl_thunks + 8 * n_gl++;
}

static void report_gl(int frames) {
    // With 4400 calls per frame the timing itself slows the game: one report in four
    static int reports = 0;
    int was = na_gl_timing;
    static int wanted = -1;
    if (wanted < 0) wanted = file_exists(DATA_PATH "medir_gl.txt");
    na_gl_timing = wanted && ++reports % 4 == 3;
    if (!was) return;
    last_gl = -1;
    uint64_t all = 0;
    uint32_t calls = 0;
    for (int i = 0; i < n_gl; i++) { all += gl[i].us; calls += gl[i].n; }
    l_info("[GLCALL] %u us, %u calls per frame", (unsigned)(all / frames), calls / frames);
    for (int k = 0; k < 14; k++) {
        int best = -1;
        for (int i = 0; i < n_gl; i++)
            if (gl[i].us && (best < 0 || gl[i].us > gl[best].us)) best = i;
        if (best < 0 || gl[best].us / frames < 15) break;
        l_info("[GLCALL]   %6u us, %5u calls: %s", (unsigned)(gl[best].us / frames), gl[best].n / frames, gl[best].name);
        gl[best].us = 0;
    }
    for (int i = 0; i < n_gl; i++) gl[i].us = gl[i].n = 0;
    for (int k = 0; k < 10; k++) {
        int best = -1;
        for (int i = 0; i < MAX_GAPS; i++)
            if (gaps[i].us && (best < 0 || gaps[i].us > gaps[best].us)) best = i;
        if (best < 0 || gaps[best].us / frames < 50) break;
        int p = gaps[best].pair - 1;
        l_info("[GAP]   %6u us, %5u times: %s -> %s", (unsigned)(gaps[best].us / frames), gaps[best].n / frames,
               gl[p / MAX_GL].name, gl[p % MAX_GL].name);
        gaps[best].us = 0;
    }
    memset(gaps, 0, sizeof(gaps));
    l_info("[GEOM] %u indices drawn, %u KB mapped, %u KB flushed per frame", na_geom.indices / frames,
           na_geom.mapped / 1024 / frames, na_geom.flushed / 1024 / frames);
    memset((void *)&na_geom, 0, sizeof(na_geom));
}

static void report_stages(int frames) {
    for (int k = 0; k < 14; k++) {
        int best = -1;
        for (int i = 0; i < n_stages; i++)
            if (stages[i].us && (best < 0 || stages[i].us > stages[best].us)) best = i;
        if (best < 0 || stages[best].us / frames < 50) break;
        l_info("[STAGE] %6u us, worst %6u, %4u calls/100 frames: %s (U+%x)", (unsigned)(stages[best].us / frames),
               (unsigned)stages[best].worst, stages[best].n * 100 / frames, stages[best].name,
               (unsigned)((uintptr_t)stages[best].real - na_libs[NA_LIB_UNITY].load_addr));
        if (stages[best].cpu) l_info("[STAGE]        of those, %u us running", (unsigned)(stages[best].cpu / frames));
        stages[best].us = 0;
    }
    for (int i = 0; i < n_stages; i++) stages[i].cpu = stages[i].us = stages[i].n = stages[i].worst = 0;
}

void na_prof_report(int frames) {
    report_stages(frames);
    report_gl(frames);
    static const char *(*method_name)(void *), *(*class_name)(void *);
    static void *(*method_class)(void *);
    if (!method_name) {
        method_name = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_method_get_name");
        method_class = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_method_get_class");
        class_name = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_class_get_name");
    }
    l_info("[PROF] C# %u us per frame", (unsigned)(total_us / frames));
    for (int k = 0; k < 14; k++) {
        entry *best = NULL;
        for (int i = 0; i < SLOTS; i++)
            if (table[i].self_us && (!best || table[i].self_us > best->self_us)) best = &table[i];
        if (!best || best->self_us / frames < 20) break;
        l_info("[PROF]   %6u us, %4u calls/100 frames: %s.%s", (unsigned)(best->self_us / frames), best->n * 100 / frames,
               class_name(method_class(best->method)), method_name(best->method));
        best->self_us = 0;
    }
    memset(table, 0, sizeof(table));
    total_us = 0;
}
#else
void *na_prof_intercept(const char *symbol) { return NULL; }
void na_prof_report(int frames) {}
void na_prof_hook_stages(void) {}
void *na_prof_gl(const char *name, void *func) { return func; }
#endif
