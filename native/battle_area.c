/* native/battle_area.c - the battle's reachable cells, found once a frame.
 *
 * Every frame of a battle marks the cells a unit can reach (0080c780 in the
 * base game). It asks 00cc8000 "is this cell reachable?" for each of them,
 * and each question maps the obstacles again and floods the field with paths
 * again from the same unit: about a tenth of a phone's frame. Nothing in the
 * battle changes between two cells of one pass, so the pass does both once:
 *
 *   occupancy 00c94470  the first answer's bits are copied for the rest
 *   setup     00cc8160  \ the first call's path grid stays for the rest,
 *   flood     00cc9d00  /  which only read it (00cca0c0)
 *   done      00cc85a0  frees the grid when the pass ends, not per cell
 *
 * Everything else of each question still runs as translated code, and nothing
 * is kept from one pass to the next. RECOMP_BATTLE_AREA=0 turns it off;
 * RECOMP_BATTLE_AREA_VERIFY=1 also does the work it saves and compares. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "x86.h"

#ifdef RECOMP_OVERRIDE_HEADER
#include RECOMP_OVERRIDE_HEADER
#endif
#ifdef RECOMP_ADDRESS_HEADER
#include RECOMP_ADDRESS_HEADER
#endif

/* The base game's; an expansion's addresses.h names its own. */
#ifndef HOMM5_AREA_FN_PASS
#define HOMM5_AREA_FN_PASS fn_0080c780      /* marks a unit's cells, RET 8 */
#define HOMM5_AREA_FN_OCCUPANCY fn_00c94470 /* ECX combat, EDX bits */
#define HOMM5_AREA_OCCUPANCY_ARGS 3
#define HOMM5_AREA_FN_SETUP fn_00cc8160 /* ECX path grid, EDX unit */
#define HOMM5_AREA_SETUP_ARGS 1
#define HOMM5_AREA_FN_FLOOD fn_00cc9d00 /* ECX path grid, (start), RET 4 */
#define HOMM5_AREA_FN_DONE fn_00cc85a0  /* ECX path grid */
#define HOMM5_AREA_DONE 0x00cc85a0
#define HOMM5_AREA_ALLOC 0x005e40b0 /* operator new, cdecl */
#endif

void HOMM5_AREA_FN_PASS(X86 *c);
void HOMM5_AREA_FN_OCCUPANCY(X86 *c);
void HOMM5_AREA_FN_SETUP(X86 *c);
void HOMM5_AREA_FN_FLOOD(X86 *c);
void HOMM5_AREA_FN_DONE(X86 *c);
uint32_t homm5_guest_call_regs(X86 *c, uint32_t fn, uint32_t ecx, uint32_t edx, const uint32_t *args, int nargs,
                               uint32_t top); /* native/phone_hud.c */

enum { WORDS = 6, MAX_ARGS = 4, MAX_BITS = 4096, MAX_CELLS = 4096 };

/* Bits: width, data, row pointers, bytes a row, height, a value. */
enum { B_WIDTH, B_DATA, B_ROWS, B_STRIDE, B_HEIGHT };
/* Path grid: data (8 bytes a cell), row pointers, width, height, mode, limit. */
enum { P_DATA, P_ROWS, P_WIDTH, P_HEIGHT };

static struct {
    X86 *thread; /* the pass runs on it; NULL outside a pass */
    int bits_known, grid_known, flooding;
    uint32_t bits_key[2 + MAX_ARGS], grid_key[1 + MAX_ARGS];
    uint32_t bits[WORDS], grid[WORDS];
    uint8_t bits_data[MAX_BITS];
} g_pass;
static uint8_t g_flooded[MAX_CELLS * 8]; /* the verifying run's copy */

static int area_mode(void) {
    static int mode = -1;
    if (mode < 0) {
        const char *off = getenv("RECOMP_BATTLE_AREA"), *verify = getenv("RECOMP_BATTLE_AREA_VERIFY");
        mode = off && off[0] == '0' ? 0 : verify && verify[0] == '1' ? 2 : 1;
    }
    return mode;
}

static void verified(int same, const char *what) {
    static uint64_t checked, wrong;
    ++checked;
    if (!same && wrong++ < 20)
        fprintf(stderr, "[area] %s differs\n", what);
    if (checked % 20000 == 0)
        fprintf(stderr, "[area] checked %llu, differing %llu\n", (unsigned long long)checked,
                (unsigned long long)wrong);
}

static int in_pass(const X86 *c) {
    return g_pass.thread == c;
}

/* Leaves the function without running it: its RET n. */
static void leave(X86 *c, uint32_t nargs) {
    const uint32_t esp = c->r[R_ESP];
    c->eip = rd32(esp);
    c->r[R_ESP] = esp + 4u + 4u * nargs;
    recomp_return(c);
}

static void read_words(uint32_t at, uint32_t *out) {
    for (int i = 0; i < WORDS; ++i)
        out[i] = rd32(at + 4u * (uint32_t)i);
}

static void write_words(uint32_t at, const uint32_t *in) {
    for (int i = 0; i < WORDS; ++i)
        wr32(at + 4u * (uint32_t)i, in[i]);
}

/* The bits are one block with evenly spaced rows, small enough to keep. */
static int plain_bits(const uint32_t *b) {
    if (!b[B_DATA] || !b[B_ROWS] || !b[B_STRIDE] || !b[B_HEIGHT] || b[B_HEIGHT] > 64u ||
        b[B_STRIDE] > MAX_BITS / b[B_HEIGHT])
        return 0;
    for (uint32_t y = 0; y < b[B_HEIGHT]; ++y)
        if (rd32(b[B_ROWS] + 4u * y) != b[B_DATA] + y * b[B_STRIDE])
            return 0;
    return 1;
}

void homm5_area_pass(X86 *c) {
    if (!area_mode() || g_pass.thread) {
        HOMM5_AREA_FN_PASS(c);
        return;
    }
    g_pass.bits_known = g_pass.grid_known = g_pass.flooding = 0;
    g_pass.thread = c;
    HOMM5_AREA_FN_PASS(c);
    g_pass.thread = NULL;
    if (g_pass.grid_known) {
        const uint32_t top = (c->r[R_ESP] - 0x400u) & ~15u, at = top + 0x40u;
        write_words(at, g_pass.grid);
        homm5_guest_call_regs(c, HOMM5_AREA_DONE, at, 0, NULL, 0, top);
        g_pass.grid_known = 0;
    }
}

void homm5_area_occupancy(X86 *c) {
    if (!in_pass(c)) {
        HOMM5_AREA_FN_OCCUPANCY(c);
        return;
    }
    const uint32_t out = c->r[R_EDX], esp = c->r[R_ESP];
    uint32_t key[2 + MAX_ARGS] = {c->r[R_ECX], 0}, was[WORDS];
    for (uint32_t i = 0; i < HOMM5_AREA_OCCUPANCY_ARGS; ++i)
        key[2 + i] = rd32(esp + 4u + 4u * i);
    read_words(out, was);
    const int fresh = !was[B_DATA] && !was[B_ROWS];
    const int hit = fresh && g_pass.bits_known && memcmp(key, g_pass.bits_key, sizeof key) == 0;
    if (hit && area_mode() == 1) {
        const uint32_t *b = g_pass.bits;
        const uint32_t size = b[B_STRIDE] * b[B_HEIGHT], top = (esp - 0x400u) & ~15u;
        const uint32_t row_bytes = 4u * b[B_HEIGHT];
        const uint32_t data = homm5_guest_call_regs(c, HOMM5_AREA_ALLOC, 0, 0, &size, 1, top);
        const uint32_t rows = homm5_guest_call_regs(c, HOMM5_AREA_ALLOC, 0, 0, &row_bytes, 1, top);
        memcpy(g_mem + data, g_pass.bits_data, size);
        for (uint32_t y = 0; y < b[B_HEIGHT]; ++y)
            wr32(rows + 4u * y, data + y * b[B_STRIDE]);
        write_words(out, b);
        wr32(out + 4u * B_DATA, data);
        wr32(out + 4u * B_ROWS, rows);
        leave(c, HOMM5_AREA_OCCUPANCY_ARGS);
        return;
    }
    HOMM5_AREA_FN_OCCUPANCY(c);
    uint32_t b[WORDS];
    read_words(out, b);
    if (hit) {
        const uint32_t *k = g_pass.bits;
        verified(plain_bits(b) && b[B_WIDTH] == k[B_WIDTH] && b[B_STRIDE] == k[B_STRIDE] &&
                     b[B_HEIGHT] == k[B_HEIGHT] && b[5] == k[5] &&
                     memcmp(g_mem + b[B_DATA], g_pass.bits_data, b[B_STRIDE] * b[B_HEIGHT]) == 0,
                 "occupancy");
    } else if (fresh && !g_pass.bits_known && plain_bits(b)) {
        memcpy(g_pass.bits_key, key, sizeof key);
        memcpy(g_pass.bits, b, sizeof b);
        memcpy(g_pass.bits_data, g_mem + b[B_DATA], b[B_STRIDE] * b[B_HEIGHT]);
        g_pass.bits_known = 1;
    }
}

/* 0: not this pass's grid, 1: the first call, 2: a later one. */
static int g_grid_step;
static uint32_t g_grid_at;

void homm5_area_setup(X86 *c) {
    if (!in_pass(c)) {
        HOMM5_AREA_FN_SETUP(c);
        return;
    }
    const uint32_t at = c->r[R_ECX];
    uint32_t key[1 + MAX_ARGS] = {c->r[R_EDX]};
    for (uint32_t i = 0; i < HOMM5_AREA_SETUP_ARGS; ++i)
        key[1 + i] = rd32(c->r[R_ESP] + 4u + 4u * i);
    const int fresh = !rd32(at + 4u * P_DATA) && !rd32(at + 4u * P_ROWS);
    g_grid_at = at;
    if (fresh && g_pass.grid_known && memcmp(key, g_pass.grid_key, sizeof key) == 0) {
        g_grid_step = 2;
        if (area_mode() == 1) {
            write_words(at, g_pass.grid);
            leave(c, HOMM5_AREA_SETUP_ARGS);
            return;
        }
    } else if (fresh && !g_pass.grid_known) {
        g_grid_step = 1;
        memcpy(g_pass.grid_key, key, sizeof key);
    } else {
        g_grid_step = 0;
    }
    HOMM5_AREA_FN_SETUP(c);
}

static uint32_t grid_bytes(const uint32_t *p) {
    const uint32_t w = p[P_WIDTH], h = p[P_HEIGHT];
    return p[P_DATA] && w && h && w <= MAX_CELLS && h <= MAX_CELLS / w ? w * h * 8u : 0u;
}

void homm5_area_flood(X86 *c) {
    const uint32_t at = c->r[R_ECX];
    if (!in_pass(c) || at != g_grid_at || !g_grid_step) {
        HOMM5_AREA_FN_FLOOD(c);
        return;
    }
    const int step = g_grid_step;
    g_grid_step = 0;
    if (step == 2 && area_mode() == 1) {
        leave(c, 1);
        return;
    }
    HOMM5_AREA_FN_FLOOD(c);
    uint32_t p[WORDS];
    read_words(at, p);
    const uint32_t size = grid_bytes(p);
    if (step == 2) {
        const uint32_t *k = g_pass.grid;
        verified(size && size == grid_bytes(k) && p[P_WIDTH] == k[P_WIDTH] &&
                     memcmp(g_mem + p[P_DATA], g_flooded, size) == 0,
                 "path grid");
    } else if (size) {
        memcpy(g_pass.grid, p, sizeof p);
        g_pass.grid_known = 1;
        if (area_mode() == 2)
            memcpy(g_flooded, g_mem + p[P_DATA], size);
    }
}

void homm5_area_done(X86 *c) {
    if (in_pass(c) && g_pass.grid_known && rd32(c->r[R_ECX] + 4u * P_DATA) == g_pass.grid[P_DATA]) {
        leave(c, 0); /* the pass frees it */
        return;
    }
    HOMM5_AREA_FN_DONE(c);
}
