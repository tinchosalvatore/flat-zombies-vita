#include <stdio.h>
#include <reent.h>
/*
 * Copyright (C) 2021      Andy Nguyen
 * Copyright (C) 2022      Rinnegatamante
 * Copyright (C) 2022-2023 Volodymyr Atamanenko
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include "reimpl/mem.h"
#include "utils/logger.h"

#include <string.h>
#include <malloc.h>
#include "na_threads.h"
#include <psp2/kernel/clib.h>

void *sceClibMemclr(void *dst, size_t len) {
    return sceClibMemset(dst, 0, len);
}

/*
 * mmap/munmap on top of malloc.
 *
 * Unity reserves memory with mmap and then munmaps the unaligned head and
 * tail of the block to get an aligned region, so munmap gets addresses inside
 * a mapping. Mappings are tracked page by page (a page unmapped twice counts
 * once, MAP_FIXED maps it back) and freed once every page is unmapped. File
 * mappings are read into memory.
 */

#include <errno.h>
#include <unistd.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include "na_modules.h"
#include "utils/utils.h"

void na_gl_log_memory(void); // na_gles3.c

#define MAP_FIXED_BIONIC 0x10
#define MAP_ANON_BIONIC 0x20
#define MAX_MAPPINGS 1024
#define MAP_PAGE 4096

typedef struct {
    uintptr_t base;
    size_t len;
    uint8_t *gone;   // one bit per page: unmapped
    size_t n_gone;   // pages unmapped
    uintptr_t from;  // who asked
} mapping;

static void mark_pages(mapping *m, uintptr_t start, uintptr_t end, int unmapped) {
    if (start < m->base) start = m->base;
    if (end > m->base + m->len) end = m->base + m->len;
    for (uintptr_t a = start & ~(uintptr_t)(MAP_PAGE - 1); a < end; a += MAP_PAGE) {
        size_t p = (a - m->base) / MAP_PAGE;
        int was = (m->gone[p / 8] >> (p % 8)) & 1;
        if (unmapped && !was) {
            m->gone[p / 8] |= 1 << (p % 8);
            m->n_gone++;
        } else if (!unmapped && was) {
            m->gone[p / 8] &= ~(1 << (p % 8));
            m->n_gone--;
        }
    }
}

/*
 * Blocks that Unity and the collector take at the start and never give back go to a piece of the
 * "phycont" memory (cached, as fast as the heap) that vitaGL left unused. The heap keeps
 * that much more for a menu that loads while the level before it is still there.
 */
#define RESERVE_SIZE (22 * 1024 * 1024)
#define RESERVE_FROM (1024 * 1024) // smaller mappings stay in the heap
/*
 * Unity asks for one very long block while it loads (11260 KB for Corridors, 10428 KB for each room;
 * 19324 KB only at the start, with the heap still empty) and gives it back afterwards. After a while the heap had 30 MB free but no piece
 * that long, and the game closed. That block has a place of its own, at the start of the reserve.
 */
#define PLACE_SIZE (11328 * 1024)
#define PLACE_FROM (9 * 1024 * 1024)
static uintptr_t place_base = 0;
static int place_taken = 0;
static uint32_t place_times = 0, place_missed = 0, extra_kb = 0;
#define UNITY_ALIGN (64 * 1024) // Unity trims its blocks to this
static void *reserve_space = NULL;
static uintptr_t reserve_base = 0;
static uint32_t reserve_used = 0;

void na_mem_reserve_init(void) { // before vitaGL takes all of it
    if (file_exists(DATA_PATH "sin_reserva.txt")) {
        l_info("[MEM] left out by sin_reserva.txt");
        return;
    }
    void *base = NULL;
    SceUID id = sceKernelAllocMemBlock("na_reserve", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, RESERVE_SIZE, NULL);
    if (id >= 0 && sceKernelGetMemBlockBase(id, &base) >= 0 && base) reserve_space = sceClibMspaceCreate((uint8_t *)base + PLACE_SIZE, RESERVE_SIZE - PLACE_SIZE);
    if (reserve_space) {
        reserve_base = (uintptr_t)base;
        place_base = (reserve_base + UNITY_ALIGN - 1) & ~(uintptr_t)(UNITY_ALIGN - 1);
    }
    l_info("[MEM] reserve of %d MB outside the heap: %s (0x%x)", RESERVE_SIZE >> 20, reserve_space ? "yes" : "no", id);
}

static int in_reserve(uintptr_t a) {
    return reserve_base && a >= reserve_base && a < reserve_base + RESERVE_SIZE;
}

// With the map lock taken, all of these
static struct { SceUID id; uintptr_t base; } extra[16];

// Last resort: what the system still has free outside the heap
static void *extra_alloc(size_t len) {
    if (len < RESERVE_FROM / 4) return NULL;
    for (int i = 0; i < 16; i++) {
        if (extra[i].base) continue;
        void *base = NULL;
        size_t size = (len + 0xFFFFF) & ~(size_t)0xFFFFF;
        SceUID id = sceKernelAllocMemBlock("na_extra", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
        if (id < 0) return NULL;
        if (sceKernelGetMemBlockBase(id, &base) < 0 || !base) {
            sceKernelFreeMemBlock(id);
            return NULL;
        }
        extra[i].id = id;
        extra[i].base = (uintptr_t)base;
        extra_kb += size / 1024;
        l_warn("[MEM] the heap has no piece of %u KB: taken from the system", (unsigned)(len / 1024));
        return base;
    }
    return NULL;
}

static int in_place(size_t len) {
    return place_base && len >= PLACE_FROM && place_base + len <= reserve_base + PLACE_SIZE;
}

static void *block_alloc(size_t len) {
    void *p = NULL;
    if (in_place(len)) {
        if (!place_taken) {
            place_taken = 1;
            place_times++;
            reserve_used += len;
            return (void *)place_base;
        }
        place_missed++;
    }
    if (reserve_space && len >= RESERVE_FROM) p = sceClibMspaceMemalign(reserve_space, MAP_PAGE, len);
    // Aligned as Unity wants it, all it trims is the end, which goes back to the heap
    if (!p && len > 4 * UNITY_ALIGN) p = memalign(UNITY_ALIGN, len);
    if (!p) p = memalign(MAP_PAGE, len);
    if (!p && reserve_space) p = sceClibMspaceMemalign(reserve_space, MAP_PAGE, len);
    if (!p) p = extra_alloc(len);
    if (in_reserve((uintptr_t)p)) reserve_used += len;
    return p;
}

static int in_extra(uintptr_t p) {
    for (int i = 0; i < 16; i++)
        if (extra[i].base && extra[i].base == p) return i + 1;
    return 0;
}

static void block_free(uintptr_t p, size_t len) {
    int x;
    if (place_base && p == place_base) {
        place_taken = 0;
        reserve_used -= len;
    } else if (in_reserve(p)) {
        reserve_used -= len;
        sceClibMspaceFree(reserve_space, (void *)p);
    } else if ((x = in_extra(p))) {
        extra_kb -= ((len + 0xFFFFF) & ~(size_t)0xFFFFF) / 1024;
        sceKernelFreeMemBlock(extra[x - 1].id);
        extra[x - 1].base = 0;
    } else free((void *)p);
}

// The end of a mapping that was given back: newlib shrinks a block where it is
static uint32_t trimmed_kb = 0;
static void trim_end(mapping *m, uintptr_t start, uintptr_t end) {
    if (end < m->base + m->len || start <= m->base || start & (MAP_PAGE - 1)) return;
    if (in_reserve(m->base) || in_extra(m->base)) return;
    size_t cut = (m->base + m->len - start) / MAP_PAGE, first = (start - m->base) / MAP_PAGE;
    if (!realloc((void *)m->base, start - m->base)) return;
    for (size_t p = first; p < first + cut; p++)
        if ((m->gone[p / 8] >> (p % 8)) & 1) m->n_gone--;
    m->len = start - m->base;
    trimmed_kb += cut * (MAP_PAGE / 1024);
}

static mapping mappings[MAX_MAPPINGS];
static SceKernelLwMutexWork map_lock;
static volatile int map_lock_ready = 0;

static void lock(void) {
    if (!map_lock_ready) {
        // first call is on the main thread (library constructors)
        sceKernelCreateLwMutex(&map_lock, "mmap", 0, 0, NULL);
        map_lock_ready = 1;
    }
    sceKernelLockLwMutex(&map_lock, 1, NULL);
}

static void unlock(void) {
    sceKernelUnlockLwMutex(&map_lock, 1);
}

static mapping *find_mapping(uintptr_t a) {
    for (int i = 0; i < MAX_MAPPINGS; i++)
        if (mappings[i].base && a >= mappings[i].base && a < mappings[i].base + mappings[i].len)
            return &mappings[i];
    return NULL;
}

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offs) {
    if (length == 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    size_t len = (length + MAP_PAGE - 1) & ~(size_t)(MAP_PAGE - 1);
    void *ret = NULL;

    lock();
    if (flags & MAP_FIXED_BIONIC) {
        mapping *m = find_mapping((uintptr_t)addr);
        if (m && (uintptr_t)addr + len <= m->base + m->len) {
            ret = addr;
            mark_pages(m, (uintptr_t)addr, (uintptr_t)addr + len, 0);
            if (fd < 0) memset(ret, 0, len);
        } else {
            unlock();
            l_error("mmap(%p, %u, MAP_FIXED): not inside a mapping", addr, (unsigned)length);
            errno = ENOMEM;
            return MAP_FAILED;
        }
    } else {
        int slot = -1;
        for (int i = 0; i < MAX_MAPPINGS; i++)
            if (!mappings[i].base) { slot = i; break; }
        uint8_t *gone = NULL;
        if (slot >= 0) {
            gone = calloc(1, (len / MAP_PAGE + 7) / 8);
            ret = gone ? block_alloc(len) : NULL;
        }
        if (!ret) {
            free(gone);
            unlock();
            l_error("mmap(%u bytes): out of memory%s", (unsigned)length, slot < 0 ? " (mapping table full)" : "");
            na_gl_log_memory();
            errno = ENOMEM;
            return MAP_FAILED;
        }
        memset(ret, 0, len);
        mappings[slot].base = (uintptr_t)ret;
        mappings[slot].len = len;
        mappings[slot].gone = gone;
        mappings[slot].n_gone = 0;
        mappings[slot].from = (uintptr_t)__builtin_return_address(0);
    }
    unlock();

    // Big blocks are always logged: they are what fills the heap
    if (length >= 4 * 1024 * 1024) {
        struct mallinfo mi = mallinfo();
        l_info("[MEM] mmap %u KB from %p: heap %u KB used", (unsigned)(length / 1024),
               __builtin_return_address(0), (unsigned)(mi.uordblks / 1024));
        na_log_stack("mmap");
    }

    if (fd >= 0) {
        off_t old = lseek(fd, 0, SEEK_CUR);
        lseek(fd, offs, SEEK_SET);
        size_t got = 0;
        while (got < length) { // read() may return less than asked
            int r = read(fd, (uint8_t *)ret + got, length - got);
            if (r <= 0) break;
            got += r;
        }
        lseek(fd, old, SEEK_SET);
        static int file_logged = 0;
        if (file_logged++ < 100)
            l_info("mmap(fd %d, off %ld, %u bytes): read %u", fd, (long)offs, (unsigned)length, (unsigned)got);
    }

    static int logged = 0;
    if (logged++ < 32)
        l_info("mmap(%p, %u, prot %d, flags 0x%x, fd %d) = %p", addr, (unsigned)length, prot, flags, fd, ret);
    return ret;
}

int munmap(void *addr, size_t length) {
    lock();
    mapping *m = find_mapping((uintptr_t)addr);
    if (m) {
        // pages are counted once even if unmapped repeatedly; the memory is
        // freed when every page of the mapping is unmapped
        mark_pages(m, (uintptr_t)addr, (uintptr_t)addr + length, 1);
        if (m->n_gone * MAP_PAGE >= m->len) {
            block_free(m->base, m->len);
            free(m->gone);
            memset(m, 0, sizeof(*m));
        } else trim_end(m, (uintptr_t)addr, (uintptr_t)addr + length);
    }
    unlock();
    return 0;
}

// Who holds what is mapped (one line in the log, with the heap's)
/* Test: with monton.txt, each report leaves monton_<n>.txt with how many blocks of malloc's there are of each size,
 * to compare two moments and see what piles up. It walks the heap of newlib (dlmalloc 2.6) from its start. */
extern char *__malloc_sbrk_base;
extern void *__malloc_av_[];
void __malloc_lock(struct _reent *);
void __malloc_unlock(struct _reent *);
static void heap_map(void) {
    static int on = -1, times = 0;
    static struct { uint32_t size, n, one; } *seen;
    enum { SEEN = 16384 };
    if (on < 0) on = file_exists(DATA_PATH "monton.txt") && (seen = malloc(SEEN * sizeof(*seen)));
    if (!on) return;
    static uint32_t sample[512][14];
    int samples = 0;
    memset(seen, 0, SEEN * sizeof(*seen));
    __malloc_lock(_REENT);
    uintptr_t at = ((uintptr_t)__malloc_sbrk_base + 7) & ~7u, top = (uintptr_t)__malloc_av_[2];
    while (at < top) {
        uint32_t size = ((uint32_t *)at)[1] & ~3u;
        if (size < 16) break;
        if (((uint32_t *)(at + size))[1] & 1) { // in use, says the next one
            uint32_t h = (size >> 3) * 2654435761u >> 18;
            while (seen[h].n && seen[h].size != size) h = (h + 1) % SEEN;
            seen[h].size = size;
            seen[h].n++;
            seen[h].one = at + 8;
            if ((size == 24 || size == 400 || size == 16 || size == 32 || size == 40) && seen[h].n % (size == 400 ? 25 : 400) == 0 && samples < 512) {
                sample[samples][0] = size;
                memcpy(&sample[samples][1], (void *)at, 12 * 4);
                sample[samples++][13] = at + 8;
            }
        }
        at += size;
    }
    __malloc_unlock(_REENT);
    char name[128];
    snprintf(name, sizeof(name), DATA_PATH "monton_%02d.txt", times);
    FILE *f = fopen(name, "w");
    if (f) {
        for (int i = 0; i < SEEN; i++)
            if (seen[i].n) fprintf(f, "%u %u %x\n", (unsigned)seen[i].size, (unsigned)seen[i].n, (unsigned)seen[i].one);
        for (int i = 0; i < samples; i++) {
            fprintf(f, "# %u %x:", (unsigned)sample[i][0], (unsigned)sample[i][13]);
            for (int j = 2; j < 12; j++) fprintf(f, " %x", (unsigned)sample[i][j + 1]);
            fprintf(f, "\n");
        }
        fclose(f);
    }
    l_info("[MEM] map of the heap %d: %s", times++, at >= top ? "whole" : "cut short");
}

void na_mem_report(void) {
    uint32_t unity = 0, il2cpp = 0, other = 0, n = 0, waste = 0;
    if (!map_lock_ready) return;
    lock();
    for (int i = 0; i < MAX_MAPPINGS; i++) {
        const mapping *m = &mappings[i];
        if (!m->base) continue;
        uint32_t kb = m->len / 1024;
        n++;
        waste += m->n_gone * (MAP_PAGE / 1024);
        if (na_libs[NA_LIB_UNITY].loaded && m->from >= na_libs[NA_LIB_UNITY].load_addr) unity += kb;
        else if (na_libs[NA_LIB_IL2CPP].loaded && m->from >= na_libs[NA_LIB_IL2CPP].load_addr) il2cpp += kb;
        else other += kb;
    }
    uint32_t r = reserve_used / 1024;
    unlock();
    l_info("[MEM] place for the big block: used %u times, taken already %u times; %u KB of block ends back in the heap; "
           "%u KB from the system", (unsigned)place_times, (unsigned)place_missed, (unsigned)trimmed_kb, (unsigned)extra_kb);
    heap_map();
    void jo_report(void); // jni_objects.c
    jo_report();
    static int64_t (*gc_heap)(void) = NULL, (*gc_used)(void) = NULL;
    if (!gc_heap && na_libs[NA_LIB_IL2CPP].loaded) {
        gc_heap = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gc_get_heap_size");
        gc_used = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_gc_get_used_size");
    }
    l_info("[MEM] mapped: %u blocks, unity %u KB, il2cpp %u KB, other %u KB (%u KB given back in parts); reserve %u KB used; "
           "C# heap %u KB, %u KB in use", (unsigned)n, (unsigned)unity, (unsigned)il2cpp, (unsigned)other, (unsigned)waste,
           (unsigned)r, gc_heap ? (unsigned)(gc_heap() / 1024) : 0, gc_used ? (unsigned)(gc_used() / 1024) : 0);
}
