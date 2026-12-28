/* bench.c - the benchmark's section marks (tools/benchmark).
 *
 * The benchmark's map and battle scripts print "BENCH <section>" where a
 * section starts. The game's own log has no window to show it in, so its
 * text writer (005fa2f0: thiscall, a zero-terminated string; RET 4) is
 * watched for that prefix and the mark goes to the host's log with the clock
 * of the frame timings (RECOMP_FRAME_TIMINGS). The guest sees only the
 * original. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "x86.h"

void fn_005fa2f0(X86 *c);

void homm5_log_text(X86 *c) {
    const uint32_t s = rd32(c->r[4] + 4u);
    if (s && s < GUEST_SIZE - 80u && memcmp(g_mem + s, "BENCH ", 6) == 0) {
        struct timespec t, up;
        clock_gettime(CLOCK_MONOTONIC, &t);
#ifdef CLOCK_BOOTTIME
        clock_gettime(CLOCK_BOOTTIME, &up); /* simpleperf's and /proc/uptime's */
#else
        up = t;
#endif
        fprintf(stderr, "[bench] %.6f %.64s up %.6f\n", (double)t.tv_sec + t.tv_nsec / 1e9,
                (const char *)g_mem + s + 6, (double)up.tv_sec + up.tv_nsec / 1e9);
    }
    fn_005fa2f0(c);
}
