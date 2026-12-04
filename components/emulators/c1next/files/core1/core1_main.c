/*
 * core1_main.c -- z3660ARM_Core_next: Previous (the NeXT emulator) on the
 * Z3660's core 1, bare metal (Xilinx standalone BSP for ps7_cortexa9_1,
 * newlib).
 *
 * The harness is the one every core 1 program has (amix-gate
 * firmware/core1/cores/h264bench/arm_main.c: control block, MMU, faults,
 * -reload, the sampler), as uae4arm's core1_main.c has it; the emulator's
 * side is the protocol in c1next_board.h:
 *
 *   files      the ROM and previous.cfg in at start-up through the window,
 *              held in memory (c1_syscalls.c); disk images block by block
 *              from the SD card through core 0, or from AMIX (c1bk.h, c1file.c)
 *   picture    the NeXT's 1120x832 -> 0x00RRGGBB into the RTG overlay's
 *              back buffer, flipped by core 0 at vblank (C1LD_W_FLIP; c1host.c)
 *   sound      48 kHz straight into the board's HDMI ring (c1host.c)
 *   input      a ring the 68k writes, read 200 times a second of the NeXT's
 *              time (c1p_poll(), from BMNeXT's event handler)
 *
 * Previous paces itself (timing.c sleeps when the NeXT is ahead of real
 * time); at core 1's speed it rarely is.  No interrupts but the sampler's,
 * no UART: core 0 owns them.  After STOP the image only waits for a reload
 * (Previous does not start twice).
 */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stddef.h>
#include <errno.h>
#include <sys/time.h>
#include "xil_mmu.h"
#include "xil_cache.h"
#include "xil_cache_l.h"
#include "xil_io.h"
#include "xil_exception.h"
#include "xtime_l.h"
#include "bench.h"
#include "c1next.h"
#include "c1next_board.h"
#include "c1bk.h"

#define RTG_BASE            0x18000000UL
#define CORE0_ACK           (*(volatile uint32_t *)0xFFFF0000)
#define WT                  0b10
#define RTG_POLICY          (0x14DE2 | (WT << 12) | (WT << 2))
#define FAULT_POLICY        0
#define ARM_PLL_CTRL        0xF8000100
#define ARM_CLK_CTRL        0xF8000120
#define RELOAD_TRAMP        0x3FF00000UL
#define RELOAD_TTB          (RELOAD_TRAMP + 0x4000UL)

/* the image's first words: the mark core 0 and armbench check, the entry */
extern void _vector_table(void);
__attribute__((section(".benchid"), used))
static const uint32_t bench_id[2] = { 0x48323634, (uint32_t)_vector_table };

#define NEXT_VERSION        HB_VERSION(0, 1, 0)     /* cores/CHANGES.md */
#define HB_PART_NEXT        0x80                    /* the NeXT emulator */
static const char core_name[16] = "next";

static volatile uint32_t *ctl = (volatile uint32_t *)(RTG_BASE + HB_CTL_OFF);
static volatile uint32_t *ua = (volatile uint32_t *)(RTG_BASE + C1NX_OFF);
static volatile uint8_t *board = (volatile uint8_t *)RTG_BASE;
volatile uint8_t *const c1p_board = (volatile uint8_t *)RTG_BASE;

static uint32_t be(uint32_t v) { return __builtin_bswap32(v); }
static void put(int w, uint32_t v) { ctl[w] = be(v); }
static uint32_t get(int w) { return be(ctl[w]); }
static void uput(int w, uint32_t v) { ua[w] = be(v); }
static uint32_t uget(int w) { return be(ua[w]); }
uint32_t c1p_uget(int w) { return uget(w); }
void c1p_uput(int w, uint32_t v) { uput(w, v); }

/* --- the heap: below the image from 0x30000000, then above it (arm_main.c) --- */
extern char _heap_start[], _heap_end[];
static char *brk_cur, *brk_end;

void *_sbrk(ptrdiff_t incr);
void *_sbrk(ptrdiff_t incr)
{
    char *p;

    if (!brk_cur) {
        brk_cur = (char *)0x30000000UL;
        brk_end = (char *)C1LD_LOAD_ADDR;
    }
    if (incr > brk_end - brk_cur) {
        if (brk_end != _heap_end && incr <= _heap_end - _heap_start) {
            brk_cur = _heap_start;
            brk_end = _heap_end;
        } else {
            errno = ENOMEM;
            return (void *)-1;
        }
    }
    p = brk_cur;
    brk_cur += incr;
    return p;
}

/* --- time: the global timer runs at half the ARM clock, read from the PLL --- */
static uint64_t tick_hz = COUNTS_PER_SECOND;

static uint64_t ticks(void)
{
    XTime t;

    XTime_GetTime(&t);
    return t;
}

uint32_t c1p_cpu_hz(void)
{
    uint32_t fbdiv = (Xil_In32(ARM_PLL_CTRL) >> 12) & 0x7F;
    uint32_t div = (Xil_In32(ARM_CLK_CTRL) >> 8) & 0x3F;

    return div ? (uint32_t)(33333333ULL * fbdiv / div) : 0;
}

uint64_t c1p_now_us(void)
{
    const uint64_t t = ticks();     /* t * 1000000 would wrap after 11.8 hours up */

    return t / tick_hz * 1000000ULL + t % tick_hz * 1000000ULL / tick_hz;
}

int _gettimeofday(struct timeval *tv, void *tz);
int _gettimeofday(struct timeval *tv, void *tz)
{
    const uint64_t us = c1p_now_us();

    (void)tz;
    if (tv) {
        tv->tv_sec = (time_t)(us / 1000000);
        tv->tv_usec = (suseconds_t)(us % 1000000);
    }
    return 0;
}

/* --- the log ring --- */
void c1p_log(const char *s)
{
    uint32_t head = uget(C1NX_W_LOG_HEAD);

    for (; *s; s++, head++)
        board[C1NX_OFF + C1NX_LOG_OFF + head % C1NX_LOG_LEN] = (uint8_t)*s;
    uput(C1NX_W_LOG_HEAD, head);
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

extern void c1_reload_tramp(uint32_t dst, uint32_t src, uint32_t size, uint32_t entry);
extern char c1_reload_tramp_end[];
__asm__(
    ".text\n.arm\n.align 5\n.global c1_reload_tramp\n"
    "c1_reload_tramp:\n"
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
    ".global c1_reload_tramp_end\nc1_reload_tramp_end:\n");

static void samp_stop(void);

static int reload_posted(void)
{
    const uint32_t src = get(W_DATA_OFF), size = get(W_DATA_SIZE), entry = get(W_FLAGS);
    const volatile uint32_t *img = (const volatile uint32_t *)(RTG_BASE + src);
    uint32_t n = (uint32_t)(c1_reload_tramp_end - (char *)c1_reload_tramp);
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
    samp_stop();                /* no interrupt into the image being overwritten */
    put(W_STATE, HB_IDLE);
    put(W_MAGIC, 0);
    put(W_STAGE, 0);
    uput(C1NX_W_MAGIC, 0);
    memcpy((void *)RELOAD_TRAMP, (const void *)c1_reload_tramp, n);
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

    samp_stop();                /* the reload below comes from this loop */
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
    uput(C1NX_W_STATE, C1NX_FAILED);
    uput(C1NX_W_ERR, C1NX_E_CORE);
    put(W_STATE, HB_ERROR);
    for (;;)
        if (get(W_STATE) == HB_RELOAD) {
            put(W_FAULT, 0);
            reload_posted();
        }
}

/*
 * --- where core 1 is (as cores/gpu/gpu.c): the private timer, 4 times a
 * second, writes the interrupted pc, lr, sp and the code addresses on the
 * stack into C1NX_W_SAMPLE.., and takes armbench -reload -force when the
 * emulator spins without faulting (nothing else could reach a hung core).
 * Own vectors, only the IRQ differs; it saves no FP state, so samp_tick()
 * uses none.
 */
#define PRIV(off)       (*(volatile uint32_t *)(0xF8F00000UL + (off)))
#define ICCICR          PRIV(0x100)
#define ICCPMR          PRIV(0x104)
#define ICCIAR          PRIV(0x10C)
#define ICCEOIR         PRIV(0x110)
#define PT_LOAD         PRIV(0x600)
#define PT_CTRL         PRIV(0x608)
#define PT_ISR          PRIV(0x60C)
#define ICDISER0        PRIV(0x1100)
#define ICDICER0        PRIV(0x1180)
#define ICDIPR_29       (*(volatile uint8_t *)0xF8F0141DUL)
#define PT_IRQ          29
#define PT_PRESCALE     255             /* half the CPU clock / 256 */
#define PT_ON           (PT_PRESCALE << 8 | 1 << 2 | 1 << 1 | 1)   /* interrupt, reload, on */

extern char __rodata_start[], _stack[];
extern void samp_vectors(void);

__asm__(".text\n"
        ".arm\n"
        ".balign 32\n"
        ".global samp_vectors\n"
        "samp_vectors:\n"
        "  b _vector_table+0\n"
        "  b _vector_table+4\n"
        "  b _vector_table+8\n"
        "  b _vector_table+12\n"
        "  b _vector_table+16\n"
        "  b _vector_table+20\n"
        "  b samp_irq\n"
        "  b _vector_table+28\n"
        "samp_irq:\n"
        "  sub lr, lr, #4\n"
        "  push {r0-r3, r12, lr}\n"
        "  mov r0, lr\n"
        "  mrs r3, cpsr\n"
        "  cps #0x1f\n"                /* the program's lr and sp */
        "  mov r1, lr\n"
        "  mov r2, sp\n"
        "  msr cpsr_c, r3\n"
        "  bl samp_tick\n"
        "  pop {r0-r3, r12, lr}\n"
        "  movs pc, lr\n");

void samp_tick(uint32_t pc, uint32_t lr, uint32_t sp);
__attribute__((used, target("general-regs-only"))) void samp_tick(uint32_t pc, uint32_t lr, uint32_t sp)
{
    const uint32_t id = ICCIAR;

    if ((id & 0x3ff) == PT_IRQ) {
        const uint32_t *w = (const uint32_t *)(sp & ~3u);
        int k = C1NX_W_SAMPLE + 4, i;

        PT_ISR = 1;
        ua[C1NX_W_SAMPLE + 1] = __builtin_bswap32(pc);
        ua[C1NX_W_SAMPLE + 2] = __builtin_bswap32(lr);
        ua[C1NX_W_SAMPLE + 3] = __builtin_bswap32(sp);
        /* libco's stacks are in the heap, below the image: at most 4096 words up */
        for (i = 0; i < 4096 && k < C1NX_W_SAMPLE_END && ((uint32_t)w & 0xFFF00000u) == (sp & 0xFFF00000u);
             i++, w++)
            if (*w >= (uint32_t)_vector_table && *w < (uint32_t)__rodata_start)
                ua[k++] = __builtin_bswap32(*w);
        while (k < C1NX_W_SAMPLE_END)
            ua[k++] = 0;
        ua[C1NX_W_SAMPLE] = __builtin_bswap32(__builtin_bswap32(ua[C1NX_W_SAMPLE]) + 1);
        /* -reload -force: the new image finds the interrupt off and answered */
        PT_CTRL = 0;
        ICCEOIR = id;
        if (get(W_STATE) == HB_RELOAD)
            reload_posted();
        PT_CTRL = PT_ON;
        return;
    }
    if ((id & 0x3ff) < 1020)
        ICCEOIR = id;
}

static void samp_start(void)
{
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0\n isb" : : "r"((uint32_t)samp_vectors));
    PT_CTRL = 0;
    PT_ISR = 1;
    PT_LOAD = (uint32_t)(tick_hz / (PT_PRESCALE + 1) / 4);     /* a quarter second, at any clock */
    ICDIPR_29 = 0xA0;
    ICDISER0 = 1u << PT_IRQ;
    ICCPMR = 0xF0;
    ICCICR = 1;
    PT_CTRL = PT_ON;
    __asm__ volatile("cpsie i");
}

static void samp_stop(void)
{
    __asm__ volatile("cpsid i");
    PT_CTRL = 0;
    PT_ISR = 1;
    ICDICER0 = 1u << PT_IRQ;
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0\n isb" : : "r"((uint32_t)_vector_table));
}

/* --- load per second, as ztop reads it --- */
static uint64_t win_start, win_idle;

static void load_window(uint64_t now)
{
    const uint64_t span = now - win_start;

    if (span < tick_hz)
        return;
    put(W_LOAD, (uint32_t)(1000 - (win_idle > span ? span : win_idle) * 1000 / span));
    put(W_HEARTBEAT, get(W_HEARTBEAT) + 1);
    put(W_NOW, (uint32_t)now);
    win_start = now;
    win_idle = 0;
}

void c1p_idle_us(unsigned us)
{
    const uint64_t t0 = ticks(), n = (uint64_t)us * tick_hz / 1000000ULL;

    while (ticks() - t0 < n)
        __asm__ volatile("nop");
    win_idle += ticks() - t0;
    load_window(ticks());
}

void c1p_next_state(int state)
{
    uput(C1NX_W_NEXT_STATE, (uint32_t)state);
}

/* --- input from the ring --- */
static void input(void)
{
    uint32_t tail = uget(C1NX_W_IN_TAIL);
    const uint32_t head = uget(C1NX_W_IN_HEAD);
    const volatile uint32_t *ev = (const volatile uint32_t *)(board + C1NX_OFF + C1NX_IN_OFF);

    while (tail != head) {
        const uint32_t e = be(ev[tail % C1NX_IN_N]);
        const uint32_t d = e & 0xFFFFFF;

        switch (e >> 24) {
        case C1NX_EV_KEY:
            c1h_key((int)(d & 0xFFFF), (d >> 16) & 1);
            break;
        case C1NX_EV_MOUSE:
            c1h_mouse((int32_t)(d << 8) >> 20, (int32_t)(d << 20) >> 20);
            break;
        case C1NX_EV_BUTTONS:
            c1h_buttons((int)(d & 7));
            break;
        }
        tail++;
    }
    uput(C1NX_W_IN_TAIL, tail);
}

/* --- commands while idle: files in --- */
static void chunk(void)
{
    const uint32_t f = uget(C1NX_W_CHUNK_FILE), off = uget(C1NX_W_CHUNK_OFF), len = uget(C1NX_W_CHUNK_LEN);
    const volatile uint32_t *fw = ua + C1NX_W_FILES + f * 3;

    if (f >= C1NX_MAX_FILES || len > C1NX_WIN_SIZE) {
        uput(C1NX_W_RESULT, (uint32_t)-1);
        return;
    }
    if (!c1fs[f].data) {                /* the first chunk makes the file */
        char name[C1NX_NAME_LEN + 1];
        int i;

        for (i = 0; i < C1NX_NAME_LEN; i++)
            name[i] = (char)board[C1NX_OFF + C1NX_NAMES_OFF + f * C1NX_NAME_LEN + i];
        name[C1NX_NAME_LEN] = 0;
        if (c1fs_add(name, be(fw[0]), (int)(be(fw[1]) & C1NX_FILE_RW)) != (int)f) {
            uput(C1NX_W_RESULT, (uint32_t)-2);
            uput(C1NX_W_ERR, C1NX_E_NOMEM);
            return;
        }
    }
    if ((size_t)off + len > c1fs[f].size) {
        uput(C1NX_W_RESULT, (uint32_t)-3);
        return;
    }
    memcpy(c1fs[f].data + off, (const void *)(board + C1NX_WIN_OFF), len);
    uput(C1NX_W_RESULT, 0);
}

/* the next changed block of a writable in-memory file into the window */
static void flush_one(void)
{
    int f;
    size_t off, len;

    if (c1fs_next_dirty(&f, &off, &len) == 0) {
        memcpy((void *)(board + C1NX_WIN_OFF), c1fs[f].data + off, len);
        uput(C1NX_W_FLUSH_FILE, (uint32_t)f);
        uput(C1NX_W_FLUSH_OFF, (uint32_t)off);
        uput(C1NX_W_FLUSH_LEN, (uint32_t)len);
        uput(C1NX_W_RESULT, 0);
    } else
        uput(C1NX_W_RESULT, (uint32_t)-1);
    uput(C1NX_W_DIRTY, c1fs_dirty_count());
}

/* --- while the NeXT runs: the 68k's commands, input, numbers --- */
static int paused;

int c1p_poll(void)
{
    uint32_t cmd;
    int stop = 0;

    if (get(W_STATE) == HB_RELOAD) {   /* armbench -reload while it runs: STOP first */
        reload_posted();
    }
    do {
        input();
        cmd = uget(C1NX_W_CMD);
        switch (cmd) {
        case C1NX_CMD_NONE:
            break;
        case C1NX_CMD_STOP:
            stop = 1;
            break;
        case C1NX_CMD_FLUSH:
            flush_one();
            break;
        case C1NX_CMD_RESET:
            c1n_reset(uget(C1NX_W_ARG) != 0);
            uput(C1NX_W_RESULT, 0);
            break;
        case C1NX_CMD_PAUSE:
            paused = uget(C1NX_W_ARG) != 0;
            uput(C1NX_W_RESULT, 0);
            break;
        case C1NX_CMD_POWER:
            c1n_power_key();
            uput(C1NX_W_RESULT, 0);
            break;
        default:
            uput(C1NX_W_RESULT, (uint32_t)-9);
            break;
        }
        if (cmd != C1NX_CMD_NONE && !stop)
            uput(C1NX_W_CMD, 0);
        if (paused && !stop)
            c1p_idle_us(10000);
    } while (paused && !stop);
    {
        uint32_t r, w, h;

        c1f_stats(&r, &w, &h);
        uput(C1NX_W_DISK_READS, r);
        uput(C1NX_W_DISK_WRITES, w);
        uput(C1NX_W_DISK_HITS, h);
        uput(C1NX_W_SPEED, (uint32_t)c1n_speed_percent());
    }
    load_window(ticks());
    return stop;
}

static void run(void)
{
    static char text[C1NX_TEXT_LEN + 1];
    const char *cfg = "/previous.cfg";
    char *line, *save;
    int i, r;

    for (i = 0; i < C1NX_TEXT_LEN; i++)
        text[i] = (char)board[C1NX_OFF + C1NX_TEXT_OFF + i];
    text[C1NX_TEXT_LEN] = 0;
    for (line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (!strncmp(line, "opt=", 4)) {
            char *eq = strchr(line + 4, '=');
            extern int host_option_set(const char *, const char *);

            if (eq) {
                *eq = 0;
                host_option_set(line + 4, eq + 1);
            }
        } else if (!strncmp(line, "cfg=", 4))
            cfg = line + 4;
    }
    uput(C1NX_W_FRAMES, 0);
    uput(C1NX_W_SKIPPED, 0);
    uput(C1NX_W_UNDERRUNS, 0);
    uput(C1NX_W_NEXT_STATE, 0);
    uput(C1NX_W_STATE, C1NX_RUNNING);
    uput(C1NX_W_CMD, 0);
    put(W_STATE, HB_RUNNING);
    c1h_video_reset();
    r = c1n_run(cfg);
    c1f_close_all();
    uput(C1NX_W_DIRTY, c1fs_dirty_count());
    if (r < 0) {
        uput(C1NX_W_ERR, C1NX_E_PREVIOUS);
        uput(C1NX_W_STATE, C1NX_FAILED);
    } else
        uput(C1NX_W_STATE, C1NX_STOPPED);
    uput(C1NX_W_CMD, 0);
    put(W_STATE, HB_DONE);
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
    Xil_L1DCacheEnable();
    put(W_STAGE, 3);
    for (i = 0; i < 0x180; i++)                 /* the 060's RAM and below: faults */
        set_section(i * 0x100000UL, FAULT_POLICY);
    for (i = 0x200; i < 0x300; i++)             /* core 0's firmware */
        set_section(i * 0x100000UL, FAULT_POLICY);
    for (i = 0x182; i < 0x1FE; i++)             /* board memory, as the emulator maps it */
        set_section(i * 0x100000UL, RTG_POLICY);
    set_section(RTG_BASE + HB_CTL_OFF, NORM_NONCACHE);     /* also C1NX_OFF, C1BK_OFF and C1LD_OFF */
    for (i = 0; i < (int)(HB_IMAGE_MAX >> 20); i++)
        set_section(RTG_BASE + HB_DATA_OFF + i * 0x100000UL, NORM_NONCACHE);
    for (i = 0; i < (int)(C1NX_WIN_SIZE >> 20); i++)
        set_section(RTG_BASE + C1NX_WIN_OFF + i * 0x100000UL, NORM_NONCACHE);
    for (i = 0; i < (int)(C1BK_BUF_SIZE >> 20); i++)
        set_section(RTG_BASE + C1BK_BUF_OFF + i * 0x100000UL, NORM_NONCACHE);
    set_section(RTG_BASE + C1NX_HDMI_OFF, NORM_NONCACHE);  /* the DMA reads DDR */
    set_section(RELOAD_TRAMP, NORM_NONCACHE);
    set_section(0xFFF00000UL, NORM_NONCACHE);
    mmu_sync();
    put(W_STAGE, 4);

    for (i = 0; i < 4; i++)
        put(W_NAME + i, (uint32_t)core_name[i * 4] << 24 | (uint32_t)core_name[i * 4 + 1] << 16 |
                        (uint32_t)core_name[i * 4 + 2] << 8 | (uint32_t)core_name[i * 4 + 3]);
    put(W_VERSION, NEXT_VERSION);
    put(W_PARTS, HB_PART_NEXT);
    if (c1p_cpu_hz())
        tick_hz = c1p_cpu_hz() / 2;
    put(W_CPU_HZ, c1p_cpu_hz());
    put(W_TICK_HZ, (uint32_t)tick_hz);
    for (i = 0; i < C1NX_W_NWORDS; i++)
        ua[i] = 0;
    uput(C1NX_W_VERSION, C1NX_VERSION);
    uput(C1NX_W_CPU_HZ, c1p_cpu_hz());
    uput(C1NX_W_STATE, C1NX_IDLE);
    uput(C1NX_W_MAGIC, C1NX_MAGIC);
    put(W_STATE, HB_IDLE);
    put(W_LOAD, 0);
    win_start = ticks();
    put(W_MAGIC, HB_MAGIC_READY);
    put(W_STAGE, 5);
    CORE0_ACK = 0;
    samp_start();

    for (;;) {
        const uint32_t cmd = uget(C1NX_W_CMD);
        const uint32_t state = uget(C1NX_W_STATE);

        if (reload_posted())
            continue;
        if (cmd == C1NX_CMD_CHUNK) {
            uput(C1NX_W_STATE, C1NX_LOADING);
            chunk();
            uput(C1NX_W_CMD, 0);
        } else if (cmd == C1NX_CMD_START && state != C1NX_STOPPED && state != C1NX_RUNNING &&
                   state != C1NX_FAILED) {
            run();
        } else if (cmd == C1NX_CMD_FLUSH) {    /* after STOP too: the last changes */
            flush_one();
            uput(C1NX_W_CMD, 0);
        } else if (cmd != C1NX_CMD_NONE) {
            uput(C1NX_W_RESULT, (uint32_t)-9);     /* not now: STOPPED needs a reload */
            uput(C1NX_W_CMD, 0);
        } else
            c1p_idle_us(1000);
    }
}
