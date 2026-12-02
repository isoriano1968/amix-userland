/*
 * core1_main.c -- z3660ARM_Core_nextbench: Previous's 68030/68040 core with
 * the CoreMark payload (nb.h) on the Z3660's core 1, bare metal (Xilinx
 * standalone BSP, newlib).  Measurement only: no NeXT hardware, no picture.
 *
 * The harness is the one every core 1 program has (amix-gate
 * firmware/core1/cores/h264bench/arm_main.c, as cut down in uae4arm's
 * core1_main.c: control block, MMU, faults, -reload); the job is armbench's:
 *
 *   armbench -reload z3660ARM_Core_nextbench.bin
 *   armbench nb-030-mmu.par      (parameters, big-endian words:)
 *      [0] "NXBN"  [1] cpu level 3 (68030) or 4 (68040)  [2] flags (1 = MMU on)
 *      [3] CoreMark iterations  [4] the NeXT's MHz (Previous's nCpuFreq)  [5] timeout s
 *
 * armbench prints the job as a "decode": frames = 68k instructions / 1000,
 * so its "fps" is thousands of 68k instructions a second; width = Previous's
 * 68k cycles / 1000, height = iterations, checksum = CoreMark's crcfinal,
 * errors = 1 if CoreMark did not validate, code = the run's status (or the
 * vector offset of a 68k exception).  Words 32-39 (armbench -dump): the
 * instructions and cycles in full, lo/hi, then cpu, flags, status, ticks/s.
 */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/time.h>
#include "xil_mmu.h"
#include "xil_cache.h"
#include "xil_cache_l.h"
#include "xil_io.h"
#include "xil_exception.h"
#include "xtime_l.h"
#include "bench.h"
#include "zzav.h"
#include "core1_net.h"
#define ZC_BLK_OFF          0x07AFB000UL    /* zzcrypto.h: its block, word 0 the magic */
#include "nb.h"

#define RTG_BASE            0x18000000UL
#define CORE0_ACK           (*(volatile uint32_t *)0xFFFF0000)
#define FAULT_POLICY        0
#define ARM_PLL_CTRL        0xF8000100
#define ARM_CLK_CTRL        0xF8000120
#define RELOAD_TRAMP        0x3FF00000UL
#define RELOAD_TTB          (RELOAD_TRAMP + 0x4000UL)

/* the image's first words: the mark core 0 and armbench check, the entry */
extern void _vector_table(void);
__attribute__((section(".benchid"), used))
static const uint32_t bench_id[2] = { 0x48323634, (uint32_t)_vector_table };

#define NB_VERSION          HB_VERSION(0, 1, 0)
static const char core_name[16] = "nextbench";

#define NB_JOB_MAGIC        0x4E58424EUL    /* "NXBN" */
enum { W_NB_INSNS_LO = 32, W_NB_INSNS_HI, W_NB_CYC_LO, W_NB_CYC_HI, W_NB_CPU, W_NB_FLAGS, W_NB_STATUS,
       W_NB_TICK_HZ };

static volatile uint32_t *ctl = (volatile uint32_t *)(RTG_BASE + HB_CTL_OFF);

static uint32_t be(uint32_t v) { return __builtin_bswap32(v); }
static void put(int w, uint32_t v) { ctl[w] = be(v); }
static uint32_t get(int w) { return be(ctl[w]); }

/* newlib's output would go to core 0's UART: the CPU core's write_log goes nowhere */
int _write(int fd, const void *buf, size_t n);
int _write(int fd, const void *buf, size_t n)
{
    (void)fd; (void)buf;
    return (int)n;
}

/* --- time: the global timer runs at half the ARM clock, read from the PLL --- */
static uint64_t tick_hz = COUNTS_PER_SECOND;

static uint64_t ticks(void)
{
    XTime t;

    XTime_GetTime(&t);
    return t;
}

static uint32_t cpu_hz(void)
{
    uint32_t fbdiv = (Xil_In32(ARM_PLL_CTRL) >> 12) & 0x7F;
    uint32_t div = (Xil_In32(ARM_CLK_CTRL) >> 8) & 0x3F;

    return div ? (uint32_t)(33333333ULL * fbdiv / div) : 0;
}

int _gettimeofday(struct timeval *tv, void *tz);
int _gettimeofday(struct timeval *tv, void *tz)
{
    const uint64_t t = ticks();

    (void)tz;
    if (tv) {
        tv->tv_sec = (time_t)(t / tick_hz);
        tv->tv_usec = (suseconds_t)(t % tick_hz * 1000000ULL / tick_hz);
    }
    return 0;
}

/* --- MMU without whole-L2 operations (core 0 does those during SCSI I/O) --- */
extern u32 MMUTable[];

static void set_section(uint32_t addr, uint32_t attr)
{
    MMUTable[addr >> 20] = attr ? (addr & 0xFFF00000UL) | attr : 0;
}

static void mmu_sync(void)
{
    Xil_L1DCacheFlush();
    __asm__ volatile("dsb\n mcr p15, 0, %0, c8, c7, 0\n mcr p15, 0, %0, c7, c5, 6\n dsb\n isb"
                     : : "r"(0) : "memory");
}

/* --- reload: a new image over this one (arm_main.c's trampoline) --- */
static inline uint32_t ttbr0(void)
{
    uint32_t v;

    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v));
    return v;
}

extern void nb_reload_tramp(uint32_t dst, uint32_t src, uint32_t size, uint32_t entry);
extern char nb_reload_tramp_end[];
__asm__(
    ".text\n.arm\n.align 5\n.global nb_reload_tramp\n"
    "nb_reload_tramp:\n"
    "  mov r4, r0\n  mov r5, r1\n  mov r6, r2\n"
    "1: ldr r7, [r1], #4\n  str r7, [r0], #4\n  subs r2, r2, #4\n  bgt 1b\n"
    "  dsb\n  mov r8, #0\n"
    "2: mov r9, #0\n"
    "3: orr r10, r9, r8\n  mcr p15, 0, r10, c7, c14, 2\n"
    "  add r9, r9, #32\n  cmp r9, #0x2000\n  blt 3b\n"
    "  adds r8, r8, #0x40000000\n  bne 2b\n"
    "  dsb\n  mrc p15, 0, r10, c1, c0, 0\n"
    "  bic r10, r10, #0x1\n  bic r10, r10, #0x4\n  bic r10, r10, #0x1000\n"
    "  mcr p15, 0, r10, c1, c0, 0\n  isb\n"
    "  mov r0, r4\n  mov r1, r5\n  mov r2, r6\n"
    "4: ldr r7, [r1], #4\n  str r7, [r0], #4\n  subs r2, r2, #4\n  bgt 4b\n"
    "  dsb\n  mov r10, #0\n"
    "  mcr p15, 0, r10, c7, c5, 0\n  mcr p15, 0, r10, c7, c5, 6\n  mcr p15, 0, r10, c8, c7, 0\n"
    "  dsb\n  isb\n  bx r3\n"
    ".global nb_reload_tramp_end\nnb_reload_tramp_end:\n");

static int reload_posted(void)
{
    const uint32_t src = get(W_DATA_OFF), size = get(W_DATA_SIZE), entry = get(W_FLAGS);
    const volatile uint32_t *img = (const volatile uint32_t *)(RTG_BASE + src);
    uint32_t n = (uint32_t)(nb_reload_tramp_end - (char *)nb_reload_tramp);
    void (*tramp)(uint32_t, uint32_t, uint32_t, uint32_t) =
        (void (*)(uint32_t, uint32_t, uint32_t, uint32_t))RELOAD_TRAMP;

    if (get(W_STATE) != HB_RELOAD)
        return 0;
    if (!(src == HB_DATA_OFF && size >= 8 && size <= HB_IMAGE_MAX && img[0] == 0x48323634 &&
          entry >= C1LD_LOAD_ADDR && entry < C1LD_LOAD_ADDR + size && !(entry & 3) &&
          C1LD_LOAD_ADDR + size <= RELOAD_TRAMP)) {
        put(W_ERRCODE, (uint32_t)-10);
        put(W_STATE, HB_ERROR);
        return 1;
    }
    put(W_STATE, HB_IDLE);
    put(W_MAGIC, 0);
    put(W_STAGE, 0);
    memcpy((void *)RELOAD_TRAMP, (const void *)nb_reload_tramp, n);
    memcpy((void *)RELOAD_TTB, (const void *)(ttbr0() & ~0x3FFFUL), 0x4000);
    __asm__ volatile("dsb\n mcr p15, 0, %0, c2, c0, 0\n isb\n mcr p15, 0, %1, c8, c7, 0\n dsb\n isb"
                     : : "r"(RELOAD_TTB), "r"(0) : "memory");
    __asm__ volatile("dsb\n mcr p15, 0, %0, c7, c5, 0\n mcr p15, 0, %0, c7, c5, 6\n isb"
                     : : "r"(0) : "memory");
    tramp(C1LD_LOAD_ADDR, RTG_BASE + src, (size + 3) & ~3UL, entry);
    return 1;   /* not reached */
}

/* --- faults: say so, then wait for a reload --- */
extern u32 DataAbortAddr, PrefetchAbortAddr, UndefinedExceptionAddr;

static void fault(void *kind)
{
    uint32_t far = 0, pc;

    switch ((uint32_t)kind) {
    case XIL_EXCEPTION_ID_DATA_ABORT_INT:
        __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(far));
        pc = DataAbortAddr;
        break;
    case XIL_EXCEPTION_ID_PREFETCH_ABORT_INT:
        __asm__ volatile("mrc p15, 0, %0, c6, c0, 2" : "=r"(far));
        pc = PrefetchAbortAddr;
        break;
    default:
        pc = UndefinedExceptionAddr;
    }
    put(W_FAULT_ADDR, far);
    put(W_FAULT_PC, pc);
    put(W_FAULT, (uint32_t)kind);
    put(W_STATE, HB_ERROR);
    for (;;)
        if (get(W_STATE) == HB_RELOAD) {
            put(W_FAULT, 0);
            reload_posted();
        }
}

/* --- load per second and the heartbeat, as ztop and armbench read them --- */
static uint64_t win_start, win_idle;
static uint32_t beat;

static void load_window(uint64_t now)
{
    const uint64_t span = now - win_start;

    if (span < tick_hz)
        return;
    put(W_LOAD, (uint32_t)(1000 - (win_idle > span ? span : win_idle) * 1000 / span));
    win_start = now;
    win_idle = 0;
}

/* while the 68k runs (every emulated ms): alive, and how far */
static uint64_t poll_last;

static void run_poll(void)
{
    const uint64_t t = ticks();

    if (t - poll_last < tick_hz / 10)
        return;
    poll_last = t;
    put(W_HEARTBEAT, ++beat);
    put(W_NOW, (uint32_t)t);
    load_window(t);
}

/* --- one job --- */
static void job(void)
{
    const volatile uint32_t *par = (const volatile uint32_t *)(RTG_BASE + HB_DATA_OFF);
    struct nb_result r;
    uint32_t level, flags, iter, mhz, timeout;

    put(W_STATE, HB_RUNNING);
    put(W_PROGRESS, 0);
    put(W_CPU_HZ, cpu_hz());
    if (get(W_DATA_SIZE) < 24 || get(W_DATA_OFF) != HB_DATA_OFF || be(par[0]) != NB_JOB_MAGIC) {
        put(W_ERRCODE, (uint32_t)-1);
        put(W_STATE, HB_ERROR);
        return;
    }
    level = be(par[1]);
    flags = be(par[2]);
    iter = be(par[3]);
    mhz = be(par[4]);
    timeout = be(par[5]);
    if ((level != 3 && level != 4) || !iter || !mhz || !timeout || timeout > 550) {
        put(W_ERRCODE, (uint32_t)-4);
        put(W_STATE, HB_ERROR);
        return;
    }
    nb_poll = run_poll;
    poll_last = ticks();
    nb_run((int)level, (int)mhz, flags, iter, nb_payload, (size_t)(nb_payload_end - nb_payload), ticks,
           tick_hz, timeout, &r);
    nb_poll = NULL;
    put(W_FRAMES, (uint32_t)(r.insns / 1000));
    put(W_WIDTH, (uint32_t)(r.cycles / 1000));
    put(W_HEIGHT, iter);
    put(W_TICKS_LO, (uint32_t)r.ticks);
    put(W_TICKS_HI, (uint32_t)(r.ticks >> 32));
    put(W_MAX_TICKS, 0);
    put(W_CHECKSUM, r.crc);
    put(W_ERRORS, !r.validated);
    put(W_ERRCODE, r.status == -1 ? r.error_vector : (uint32_t)r.status);
    put(W_NB_INSNS_LO, (uint32_t)r.insns);
    put(W_NB_INSNS_HI, (uint32_t)(r.insns >> 32));
    put(W_NB_CYC_LO, (uint32_t)r.cycles);
    put(W_NB_CYC_HI, (uint32_t)(r.cycles >> 32));
    put(W_NB_CPU, level);
    put(W_NB_FLAGS, flags);
    put(W_NB_STATUS, (uint32_t)r.status);
    put(W_NB_TICK_HZ, (uint32_t)tick_hz);
    put(W_STATE, r.status == 0 && r.validated ? HB_DONE : HB_ERROR);
}

int main(void)
{
    int i;

    set_section(RTG_BASE + HB_CTL_OFF, NORM_NONCACHE);
    mmu_sync();
    put(W_STAGE, 1);
    put(W_FAULT, 0);
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_DATA_ABORT_INT, fault, (void *)XIL_EXCEPTION_ID_DATA_ABORT_INT);
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_PREFETCH_ABORT_INT, fault,
                                 (void *)XIL_EXCEPTION_ID_PREFETCH_ABORT_INT);
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_UNDEFINED_INT, fault, (void *)XIL_EXCEPTION_ID_UNDEFINED_INT);
    put(W_STAGE, 2);
    Xil_ICacheEnable();
    Xil_L1DCacheEnable();       /* the L2 is core 0's, already on */
    put(W_STAGE, 3);
    /* keep off the 060's RAM and core 0's firmware: a stray pointer faults;
       of the board memory only what armbench shares, uncached */
    for (i = 0; i < 0x180; i++)
        set_section(i * 0x100000UL, FAULT_POLICY);
    for (i = 0x200; i < 0x300; i++)
        set_section(i * 0x100000UL, FAULT_POLICY);
    set_section(RTG_BASE + HB_CTL_OFF, NORM_NONCACHE);
    for (i = 0; i < (int)(HB_IMAGE_MAX >> 20); i++)   /* a reload reads the image from it */
        set_section(RTG_BASE + HB_DATA_OFF + i * 0x100000UL, NORM_NONCACHE);
    set_section(RTG_BASE + C1NET_OFF, NORM_NONCACHE);   /* core 0 writes the network's words */
    set_section(RELOAD_TRAMP, NORM_NONCACHE);
    set_section(0xFFF00000UL, NORM_NONCACHE);
    mmu_sync();
    put(W_STAGE, 4);

    for (i = 0; i < 4; i++)
        put(W_NAME + i, (uint32_t)core_name[i * 4] << 24 | (uint32_t)core_name[i * 4 + 1] << 16 |
                        (uint32_t)core_name[i * 4 + 2] << 8 | (uint32_t)core_name[i * 4 + 3]);
    put(W_VERSION, NB_VERSION);
    put(W_PARTS, 0);
    if (cpu_hz())
        tick_hz = cpu_hz() / 2;
    put(W_CPU_HZ, cpu_hz());
    put(W_TICK_HZ, (uint32_t)tick_hz);
    put(W_STATE, HB_IDLE);
    put(W_LOAD, 0);
    win_start = ticks();
    /* as arm_main.c: this image has no player, no network and no zzcrypto, so
       AMIX must not find their marks from the image before */
    ((volatile uint32_t *)(RTG_BASE + ZZAV_OFF))[ZZAV_W_CMD] = 0;
    ((volatile uint32_t *)(RTG_BASE + ZZAV_OFF))[ZZAV_W_MAGIC] = 0;
    if (((volatile uint32_t *)(RTG_BASE + C1NET_OFF))[C1NET_W_MAGIC] == C1NET_MAGIC) {
        ((volatile uint32_t *)(RTG_BASE + C1NET_OFF))[C1NET_W_ON] = 0;
        for (i = C1NET_W_UP; i < C1NET_W_REPORT_END; i++)
            ((volatile uint32_t *)(RTG_BASE + C1NET_OFF))[i] = 0;
    }
    ((volatile uint32_t *)(RTG_BASE + ZC_BLK_OFF))[0] = 0;
    put(W_MAGIC, HB_MAGIC_READY);
    put(W_STAGE, 5);
    CORE0_ACK = 0;

    for (;;) {
        uint64_t t0, t1;

        if (reload_posted())
            continue;
        if (get(W_STATE) == HB_POSTED) {
            job();
            win_start = ticks();
            win_idle = 0;
            continue;
        }
        t0 = ticks();
        put(W_HEARTBEAT, ++beat);
        put(W_NOW, (uint32_t)t0);
        while (ticks() - t0 < tick_hz / 1000)
            __asm__ volatile("nop");
        t1 = ticks();
        win_idle += t1 - t0;
        load_window(t1);
    }
}
