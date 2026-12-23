#ifndef NA_PROF_H
#define NA_PROF_H
/*
 * Time per C# method that Unity calls (Update, FixedUpdate, coroutines, ...): Unity
 * reaches all of them through il2cpp_runtime_invoke, which it finds with dlsym.
 */
void *na_prof_intercept(const char *symbol); // NULL: not one of ours
void *na_prof_gl(const char *name, void *func); // func, timed
void na_prof_hook_stages(void);               // once, when the game runs: times the engine's own stages
void na_prof_report(int frames);             // logs the most expensive ones and starts over
#endif
