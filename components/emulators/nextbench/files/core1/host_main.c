/*
 * host_main.c -- nextbench on the PC: the same runs as the core 1 image, with
 * the host's clock.  Built natively (the P52 reference) and for ARM under
 * qemu-arm (a check that the ARM build works, not a speed figure).
 *
 *   nbhost [iterations [timeout]]   runs 68030 and 68040, MMU off and on
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "nb.h"

static uint64_t now_us(void)
{
    struct timeval tv;

    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000u + (uint64_t)tv.tv_usec;
}

int main(int argc, char **argv)
{
    const uint32_t iter = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 300;
    const unsigned timeout = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 0) : 600;
    static const struct { int level, mhz; uint32_t flags; const char *name; } runs[] = {
        { 3, 25, 0, "68030 MMU off" },
        { 3, 25, NB_F_MMU, "68030 MMU on " },
        { 4, 25, 0, "68040 MMU off" },
        { 4, 25, NB_F_MMU, "68040 MMU on " },
    };
    unsigned i;
    int bad = 0;

    for (i = 0; i < sizeof(runs) / sizeof(runs[0]); i++) {
        struct nb_result r;
        double s, mips, mhz;

        nb_run(runs[i].level, runs[i].mhz, runs[i].flags, iter, nb_payload,
               (size_t)(nb_payload_end - nb_payload), now_us, 1000000, timeout, &r);
        s = r.ticks / 1e6;
        mips = s > 0 ? r.insns / s / 1e6 : 0;
        mhz = s > 0 ? r.cycles / s / 1e6 : 0;
        printf("%s: status %d, %s, crc %04x, %u iterations, %llu insns, %llu cycles in %.3f s: "
               "%.2f MIPS, %.1f emulated MHz, %.2f CoreMark, %.2f cycles/insn\n",
               runs[i].name, r.status, r.validated ? "validated" : "NOT validated", (unsigned)r.crc, iter,
               (unsigned long long)r.insns, (unsigned long long)r.cycles, s, mips, mhz,
               s > 0 ? iter / s : 0.0, r.insns ? (double)r.cycles / r.insns : 0.0);
        if (r.status == -1)
            printf("  exception vector offset %#x\n", r.error_vector);
        if (r.status || !r.validated) {
            printf("%s\n", nb_text());
            bad = 1;
        }
        fflush(stdout);
    }
    return bad;
}
