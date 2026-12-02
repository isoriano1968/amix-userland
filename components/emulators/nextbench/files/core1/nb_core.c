/*
 * nb_core.c -- nextbench: what Previous's CPU core needs from the rest of
 * Previous, cut to a benchmark machine (see nb.h), and nb_run().
 *
 * The CPU core itself (src/cpu, src/softfloat, m68000.c) is Previous's,
 * unchanged.  What replaces Previous here:
 *   memory.c   the bank tables and a RAM bank written as Previous's main
 *              memory (mem_ram_bank0_*: mask + do_get_mem_*), a 128 KB vector
 *              "ROM", the bench's I/O page; everything else bus errors
 *   cycInt.c   CycInt_AddCycles() as Previous has it (the main counter, the
 *              cycle event list head, the periodic time check), with one
 *              event list entry, and the instruction count
 *   the rest   the debugger, i860, reset and main loop hooks: empty
 */
#include "sysconfig.h"
#include "sysdeps.h"
#include "maccess.h"
#include "memory.h"
#include "newcpu.h"
#include "configuration.h"
#include "m68000.h"
#include "cycInt.h"
#include "dimension.hpp"
#include "nb.h"

/* --- what Previous's other files define --- */
CNF_PARAMS ConfigureParams;
volatile bool bQuitProgram;
int scrIntLevel;
int debugging;
int exception_debugging;
struct cpum2c m2cregs[] = { { -1, 0, NULL } };
uint64_t nCyclesMainCounter;
FILE *TraceFile;                /* log.h: traces only in builds that keep them */

void debug(void) { }
void debug_exception(int nr) { (void)nr; }
void DebugCpu_Check(void) { }
void disasm_init(void) { }
void Main_Halt(void) { M68000_Stop(); }
void Reset_Warm(void) { }
/* no NeXTdimension: i860.cpp's default */
static void i860_run_nop(int nHostCycles) { (void)nHostCycles; }
i860_run_func i860_Run = i860_run_nop;

bool debug_get_prefetch(int idx, uae_u16 *opword)
{
    (void)idx;
    *opword = 0;
    return false;
}

uae_u32 m68k_disasm_2(TCHAR *buf, int bufsize, uaecptr pc, uae_u16 *bufpc, int bufpccount, uaecptr *nextpc,
                      int cnt, uae_u32 *seaddr, uae_u32 *deaddr, uaecptr lastpc, int safemode)
{
    (void)bufpc; (void)bufpccount; (void)cnt; (void)seaddr; (void)deaddr; (void)lastpc; (void)safemode;
    if (buf && bufsize)
        buf[0] = 0;
    if (nextpc)
        *nextpc = pc + 2;
    return pc + 2;
}

/* --- memory --- */
uae_u8 *NEXTVideo, *NEXTRam, *NEXTRom, *NEXTIo;
uae_u8 ce_banktype[65536], ce_cachable[65536];
mem_get_func bank_lget[65536], bank_wget[65536], bank_bget[65536];
mem_put_func bank_lput[65536], bank_wput[65536], bank_bput[65536];

static uae_u32 ram_mask = NB_RAM_SIZE - 1;

static uae_u32 mem_ram_lget(uaecptr addr) { addr &= ram_mask; return do_get_mem_long(NEXTRam + addr); }
static uae_u32 mem_ram_wget(uaecptr addr) { addr &= ram_mask; return do_get_mem_word(NEXTRam + addr); }
static uae_u32 mem_ram_bget(uaecptr addr) { addr &= ram_mask; return NEXTRam[addr]; }
static void mem_ram_lput(uaecptr addr, uae_u32 l) { addr &= ram_mask; do_put_mem_long(NEXTRam + addr, l); }
static void mem_ram_wput(uaecptr addr, uae_u32 w) { addr &= ram_mask; do_put_mem_word(NEXTRam + addr, w); }
static void mem_ram_bput(uaecptr addr, uae_u32 b) { addr &= ram_mask; NEXTRam[addr] = b; }

#define ROM_MASK (NB_ROM_SIZE - 1)
static uae_u32 mem_rom_lget(uaecptr addr) { addr &= ROM_MASK; return do_get_mem_long(NEXTRom + addr); }
static uae_u32 mem_rom_wget(uaecptr addr) { addr &= ROM_MASK; return do_get_mem_word(NEXTRom + addr); }
static uae_u32 mem_rom_bget(uaecptr addr) { addr &= ROM_MASK; return NEXTRom[addr]; }
static void mem_rom_put(uaecptr addr, uae_u32 v) { (void)addr; (void)v; }

static uae_u32 berr_lget(uaecptr addr)
{
    M68000_BusError(addr, BUS_ERROR_READ, BUS_ERROR_SIZE_LONG, BUS_ERROR_ACCESS_DATA, 0);
    return 0;
}
static uae_u32 berr_wget(uaecptr addr)
{
    M68000_BusError(addr, BUS_ERROR_READ, BUS_ERROR_SIZE_WORD, BUS_ERROR_ACCESS_DATA, 0);
    return 0;
}
static uae_u32 berr_bget(uaecptr addr)
{
    M68000_BusError(addr, BUS_ERROR_READ, BUS_ERROR_SIZE_BYTE, BUS_ERROR_ACCESS_DATA, 0);
    return 0;
}
static void berr_lput(uaecptr addr, uae_u32 v)
{
    M68000_BusError(addr, BUS_ERROR_WRITE, BUS_ERROR_SIZE_LONG, BUS_ERROR_ACCESS_DATA, v);
}
static void berr_wput(uaecptr addr, uae_u32 v)
{
    M68000_BusError(addr, BUS_ERROR_WRITE, BUS_ERROR_SIZE_WORD, BUS_ERROR_ACCESS_DATA, v);
}
static void berr_bput(uaecptr addr, uae_u32 v)
{
    M68000_BusError(addr, BUS_ERROR_WRITE, BUS_ERROR_SIZE_BYTE, BUS_ERROR_ACCESS_DATA, v);
}

/* --- the run's state --- */
static struct {
    uint64_t (*clock)(void);
    uint64_t clock_hz, t_start, deadline;
    uint64_t insns, s_insns, s_cycles;
    struct nb_result *r;
    int done;
} nb;

void (*nb_poll)(void);

static void nb_mark(uae_u32 v)
{
    const uint64_t t = nb.clock();

    if ((v & 0xFFFFFF00u) != NB_MARK(0))
        return;
    switch (v & 0xFF) {
    case 'S':
        nb.s_insns = nb.insns;
        nb.s_cycles = nCyclesMainCounter;
        nb.t_start = t;
        break;
    case 'E':
        nb.r->insns = nb.insns - nb.s_insns;
        nb.r->cycles = nCyclesMainCounter - nb.s_cycles;
        nb.r->ticks = t - nb.t_start;
        break;
    case 'D':
        nb.done = 1;
        M68000_Stop();
        break;
    case 'X':
        nb.r->status = -1;
        nb.done = 1;
        M68000_Stop();
        break;
    }
}

static uae_u32 io_lget(uaecptr addr) { (void)addr; return 0; }
static uae_u32 io_wget(uaecptr addr) { (void)addr; return 0; }
static uae_u32 io_bget(uaecptr addr) { (void)addr; return 0; }
static void io_lput(uaecptr addr, uae_u32 v)
{
    if (addr == NB_IO_ARG)
        nb.r->error_vector = v;
    else if (addr == NB_IO_MARK)
        nb_mark(v);
}
static void io_put(uaecptr addr, uae_u32 v) { (void)addr; (void)v; }

static addrbank ram_bank = { mem_ram_lget, mem_ram_wget, mem_ram_bget, mem_ram_lput, mem_ram_wput, mem_ram_bput };
static addrbank rom_bank = { mem_rom_lget, mem_rom_wget, mem_rom_bget, mem_rom_put, mem_rom_put, mem_rom_put };
static addrbank io_bank = { io_lget, io_wget, io_bget, io_lput, io_put, io_put };
static addrbank berr_bank = { berr_lget, berr_wget, berr_bget, berr_lput, berr_wput, berr_bput };

void map_banks(addrbank *bank, uae_u32 start, uae_u32 size)
{
    uae_u32 i;

    for (i = start >> 16; i < (start + size) >> 16 || (size && i == start >> 16 && size < 0x10000); i++) {
        bank_lget[i] = bank->lget;
        bank_wget[i] = bank->wget;
        bank_bget[i] = bank->bget;
        bank_lput[i] = bank->lput;
        bank_wput[i] = bank->wput;
        bank_bput[i] = bank->bput;
    }
}

int memory_init(void)
{
    if (!NEXTRam)
        NEXTRam = malloc(NB_RAM_SIZE);
    if (!NEXTRom)
        NEXTRom = malloc(NB_ROM_SIZE);
    if (!NEXTRam || !NEXTRom)
        return -1;
    memset(NEXTRam, 0, NB_RAM_SIZE);
    memset(NEXTRom, 0, NB_ROM_SIZE);
    map_banks(&berr_bank, 0, 0x10000u * 0xFFFFu);
    map_banks(&berr_bank, 0xFFFF0000u, 0x10000u);
    map_banks(&rom_bank, NB_ROM_BASE, NB_ROM_SIZE);
    map_banks(&io_bank, NB_IO_BASE, 0x10000);
    map_banks(&ram_bank, NB_RAM_BASE, NB_RAM_SIZE);
    return 0;
}

void memory_uninit(void)
{
}

/*
 * --- cycInt.c's CycInt_AddCycles(), Previous's per-instruction hook
 * (newcpu.c run_other_MPUs -> M68000_AddCycles): the same work with an
 * empty event list, the time check every CHECK_INTERVAL; here it also counts
 * instructions, stops a run past its time, and gives the host a look
 */
#define CHECK_INTERVAL  1000    /* us, as cycInt.c */
static uint64_t first_event_time = UINT64_MAX, nCheckCycles;

void CycInt_AddCycles(int Cycles)
{
    nCyclesMainCounter += Cycles;
    nb.insns++;
    if (first_event_time <= nCyclesMainCounter)
        first_event_time = UINT64_MAX;
    if (nCheckCycles <= nCyclesMainCounter) {
        nCheckCycles = nCyclesMainCounter + CHECK_INTERVAL * ConfigureParams.System.nCpuFreq;
        if (nb.clock() > nb.deadline && !nb.done) {
            nb.r->status = -2;
            nb.done = 1;
            M68000_Stop();
        }
        if (nb_poll)
            nb_poll();
    }
}

/* --- one run --- */
static void put_be32(uae_u8 *p, uint32_t v)
{
    p[0] = (uae_u8)(v >> 24);
    p[1] = (uae_u8)(v >> 16);
    p[2] = (uae_u8)(v >> 8);
    p[3] = (uae_u8)v;
}

const char *nb_text(void)
{
    static char text[NB_TEXT_LEN + 1];

    if (!NEXTRam)
        return "";
    memcpy(text, NEXTRam + (NB_TEXT - NB_RAM_BASE), NB_TEXT_LEN);
    text[NB_TEXT_LEN] = 0;
    return text;
}

int nb_run(int cpu_level, int mhz, uint32_t flags, uint32_t iterations,
           const void *payload, size_t size, uint64_t (*clock)(void), uint64_t clock_hz,
           unsigned timeout, struct nb_result *r)
{
    static int inited;
    uae_u8 *par;
    int i;

    memset(r, 0, sizeof(*r));
    memset(&nb, 0, sizeof(nb));
    nb.r = r;
    nb.clock = clock;
    nb.clock_hz = clock_hz;
    if (size > NB_RAM_SIZE / 2 || memory_init() < 0) {
        r->status = -3;
        return -1;
    }
    /* the vectors: reset SSP/PC, everything else to the payload's error stop
       (its entry + 4: crt0.S starts with bra.w start, then the error code) */
    put_be32(NEXTRom + 0, NB_STACK);
    put_be32(NEXTRom + 4, NB_RAM_BASE);
    for (i = 2; i < 256; i++)
        put_be32(NEXTRom + i * 4, NB_RAM_BASE + 4);
    memcpy(NEXTRam, payload, size);
    par = NEXTRam + (NB_PARAM - NB_RAM_BASE);
    put_be32(par + NB_P_FLAGS * 4, flags);
    put_be32(par + NB_P_CPU * 4, cpu_level == 4 ? 68040 : 68030);
    put_be32(par + NB_P_ITER * 4, iterations);
    put_be32(par + NB_P_SEED1 * 4, 0);          /* CoreMark's performance run */
    put_be32(par + NB_P_SEED2 * 4, 0);
    put_be32(par + NB_P_SEED3 * 4, 0x66);

    /* Previous's configuration of a NeXT Computer (68030 + 68882) or a
       NeXTstation (68040), then m68000.c's own set-up */
    memset(&ConfigureParams, 0, sizeof(ConfigureParams));
    ConfigureParams.System.nCpuLevel = cpu_level;
    ConfigureParams.System.nCpuFreq = mhz;
    ConfigureParams.System.bCompatibleCpu = false;
    ConfigureParams.System.bMMU = true;
    ConfigureParams.System.bTurbo = mhz > 25;
    ConfigureParams.System.n_FPUType = cpu_level == 4 ? FPU_CPU : FPU_68882;
    nCyclesMainCounter = 0;
    nCheckCycles = 0;
    first_event_time = UINT64_MAX;
    if (!inited) {
        M68000_Init();
        inited = 1;
    }
    M68000_CheckCpuSettings();
    M68000_Reset();
    nb.deadline = clock() + (uint64_t)timeout * clock_hz;
    M68000_Start();
    r->total_insns = nb.insns;
    {
        const char *t = strstr(nb_text(), "crcfinal");

        r->crc = t && (t = strstr(t, "0x")) != NULL ? (uint32_t)strtoul(t + 2, NULL, 16) : 0;
    }
    r->validated = strstr(nb_text(), "Correct operation validated") != NULL;
    if (!nb.done && !r->status)
        r->status = -3;
    return r->status ? -1 : 0;
}

/* --- debug.c's reads (only error messages use them): through the banks --- */
uae_u32 get_byte_debug(uaecptr addr) { return get_byte(addr); }
uae_u32 get_word_debug(uaecptr addr) { return get_word(addr); }
uae_u32 get_long_debug(uaecptr addr) { return get_long(addr); }
