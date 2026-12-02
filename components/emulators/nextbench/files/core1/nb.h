/*
 * nb.h -- nextbench: Previous's 68030/68040 CPU core (WinUAE's, as Previous
 * builds and configures it) running a 68k benchmark from memory, without the
 * rest of the NeXT.  The same code runs on the PC (host_main.c) and on the
 * Z3660's core 1 (core1_main.c).
 *
 * The 68k's world (nb_mem.c), NeXT addresses:
 *   0x00000000  128 KB "ROM": reset SSP/PC and the vectors (all to an error stop)
 *   0x02000000  the bench's I/O page: a long write to NB_IO_MARK is a mark
 *   0x04000000  RAM (NB_RAM_SIZE), the payload at its start, the parameters
 *               at NB_PARAM, CoreMark's report at NB_TEXT
 */
#ifndef NB_H
#define NB_H
#include <stdint.h>
#include <stddef.h>

#define NB_ROM_BASE     0x00000000u
#define NB_ROM_SIZE     0x00020000u
#define NB_IO_BASE      0x02000000u
#define NB_IO_MARK      (NB_IO_BASE + 0)        /* "NBS"+x: x = 'S' start, 'E' end, 'D' done, 'X' error */
#define NB_IO_ARG       (NB_IO_BASE + 4)        /* the error's vector offset (with 'X') */
#define NB_RAM_BASE     0x04000000u
#define NB_RAM_SIZE     0x01000000u             /* 16 MB, the NeXT Computer's base */
#define NB_PARAM        (NB_RAM_BASE + NB_RAM_SIZE - 0x2000)   /* longs: flags, cpu, iterations, seeds */
/* (the 68k side has these addresses in files/m68k/nbpayload.h) */
#define NB_TEXT         (NB_RAM_BASE + NB_RAM_SIZE - 0x8000)   /* the report, NUL-ended, 16 KB */
#define NB_TEXT_LEN     0x4000u
#define NB_STACK        (NB_RAM_BASE + NB_RAM_SIZE - 0x10000)

#define NB_MARK(c)      (0x4E425300u | (uint8_t)(c))   /* "NBS?" */

/* NB_PARAM words (big-endian in the 68k's RAM) */
enum { NB_P_FLAGS, NB_P_CPU, NB_P_ITER, NB_P_SEED1, NB_P_SEED2, NB_P_SEED3 };
#define NB_F_MMU        1       /* the payload turns the MMU on: identity map, 8 KB pages, as NeXTSTEP */

struct nb_result {
    uint64_t insns;             /* 68k instructions from 'S' to 'E' */
    uint64_t cycles;            /* Previous's 68k cycle count for them */
    uint64_t ticks;             /* host clock ticks for them */
    uint64_t total_insns;       /* reset to 'D' */
    uint32_t crc;               /* CoreMark's crcfinal (from its report) */
    uint32_t validated;         /* the report says "Correct operation validated" */
    uint32_t error_vector;      /* 'X': the vector offset of the exception, else 0 */
    int status;                 /* 0 done, -1 error mark, -2 timeout, -3 setup */
};

/* run the payload once: cpu_level 3 (68030) or 4 (68040), as Previous's
   ConfigureParams.System.nCpuLevel; mhz the NeXT's clock (Previous's
   nCpuFreq); clock() and clock_hz the host's timer; timeout in seconds */
int nb_run(int cpu_level, int mhz, uint32_t flags, uint32_t iterations,
           const void *payload, size_t size, uint64_t (*clock)(void), uint64_t clock_hz,
           unsigned timeout, struct nb_result *r);

/* the report CoreMark printed (NB_TEXT), valid after nb_run */
const char *nb_text(void);

/* the payload, linked into the program (payload.S) */
extern const uint8_t nb_payload[], nb_payload_end[];

/* a hook while the 68k runs (every emulated millisecond); core 1 polls
   for a reload there */
extern void (*nb_poll)(void);

#endif
