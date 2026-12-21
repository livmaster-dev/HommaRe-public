/* Stores of the functions that build vertices in the renderer's lazy buffers
 * (game.toml [translate] vb_writers; tools/recomp/translate.py includes this
 * and gives those functions these stores).
 *
 * The buffers' pages are write-protected so that a store from anywhere marks
 * its page (dx/d3d9.cpp): a fault or a hint, an mprotect to open the page and
 * one to close it, every frame. A battle's particles touch about 200 pages a
 * frame, one at a time, and the 650 mprotects took a sixth of the game
 * thread's frame on a Pixel Fold (2026-12-21). Where the arena has a second
 * mapping (g_mem_alias, runtime/memory.cpp) these functions store through it:
 * the page is marked as the fault would mark it and stays protected, so any
 * other function's store is still caught. */
#ifndef RECOMP_VB_STORE_H
#define RECOMP_VB_STORE_H
#include "x86.h"

/* The arena's second mapping, always writable: guest address a is also at
 * g_mem_alias + a. NULL where there is none. */
extern RECOMP_LOCAL uint8_t *g_mem_alias;

#define RECOMP_VB_STORE(name, type, plain)                               \
    static inline void name(uint32_t a, type v) {                        \
        const uint32_t off = a - g_track_base;                           \
        if (off < g_track_len && g_track_len - off >= sizeof v) {        \
            uint8_t *alias = g_mem_alias;                                \
            if (alias) {                                                 \
                g_track_pages[off >> 12] = 1;                            \
                g_track_pages[(off + (uint32_t)sizeof v - 1u) >> 12] = 1; \
                memcpy(alias + a, &v, sizeof v);                         \
                return;                                                  \
            }                                                            \
        }                                                                \
        plain(a, v);                                                     \
    }
RECOMP_VB_STORE(vb_wr8, uint8_t, wr8)
RECOMP_VB_STORE(vb_wr16, uint16_t, wr16)
RECOMP_VB_STORE(vb_wr32, uint32_t, wr32)
RECOMP_VB_STORE(vb_wr64, uint64_t, wr64)
RECOMP_VB_STORE(vb_wrf32, float, wrf32)
RECOMP_VB_STORE(vb_wrf64, double, wrf64)
#endif
