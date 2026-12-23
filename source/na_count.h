#ifndef NA_COUNT_H
#define NA_COUNT_H
#include <stdint.h>
// Calls per frame to the imported functions, see na_count.c
uintptr_t na_count_wrap(const char *name, uintptr_t func);
void na_count_this_thread(int which); // 0 main, 1 render
void na_count_report(int frames);
#endif
