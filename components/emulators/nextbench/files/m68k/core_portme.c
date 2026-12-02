/*
 * core_portme.c -- CoreMark's platform for the nextbench payload (see
 * core_portme.h), and the MMU set-up crt0.S calls first.
 */
#include <stdarg.h>
#include "coremark.h"
#include "nbpayload.h"

#define PARAM(i)    (((volatile ee_u32 *)NB_PARAM)[i])
#define MARK(v)     (*(volatile ee_u32 *)NB_IO_MARK = (v))

ee_u32 default_num_contexts = 1;

/* SEED_FUNC: seeds 1-3 (0, 0, 0x66: the performance run), 4 the iterations,
   5 all algorithms */
ee_s32 portme_sys1(void) { return (ee_s32)PARAM(NB_P_SEED1); }
ee_s32 portme_sys2(void) { return (ee_s32)PARAM(NB_P_SEED1 + 1); }
ee_s32 portme_sys3(void) { return (ee_s32)PARAM(NB_P_SEED1 + 2); }
ee_s32 portme_sys4(void) { return (ee_s32)PARAM(NB_P_ITER); }
ee_s32 portme_sys5(void) { return 0; }

void start_time(void)
{
    MARK(NB_MARK_S);
}

void stop_time(void)
{
    MARK(NB_MARK_E);
}

/* the host has the real time; ten "seconds" keep CoreMark's own sums sane */
#define EE_TICKS_PER_SEC 1000
CORE_TICKS get_time(void)
{
    return 10 * EE_TICKS_PER_SEC;
}

secs_ret time_in_secs(CORE_TICKS ticks)
{
    return ticks / EE_TICKS_PER_SEC;
}

void portable_init(core_portable *p, int *argc, char *argv[])
{
    (void)argc; (void)argv;
    p->portable_id = 1;
    *(volatile char *)NB_TEXT = 0;
}

void portable_fini(core_portable *p)
{
    p->portable_id = 0;
}

/* a small printf into the report: %d %u %x %s %c %ld %lu %lx, widths ignored */
static char *out = (char *)NB_TEXT;

static void put(char c)
{
    if (out < (char *)NB_TEXT + NB_TEXT_LEN - 1) {
        *out++ = c;
        *out = 0;
    }
}

static void num(unsigned long v, int base, int neg)
{
    char b[12];
    int n = 0;

    if (neg)
        put('-');
    do {
        b[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    while (n)
        put(b[--n]);
}

int ee_printf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put(*fmt);
            continue;
        }
        fmt++;
        while ((*fmt >= '0' && *fmt <= '9') || *fmt == '-' || *fmt == '.')
            fmt++;
        if (*fmt == 'l')
            fmt++;
        switch (*fmt) {
        case 'd': { long v = va_arg(ap, long); num(v < 0 ? -v : v, 10, v < 0); break; }
        case 'u': num(va_arg(ap, unsigned long), 10, 0); break;
        case 'x': case 'X': num(va_arg(ap, unsigned long), 16, 0); break;
        case 's': { const char *s = va_arg(ap, const char *); while (*s) put(*s++); break; }
        case 'c': put((char)va_arg(ap, int)); break;
        case 'f': (void)va_arg(ap, double); put('?'); break;
        default: put(*fmt);
        }
    }
    va_end(ap);
    return 0;
}

/*
 * The MMU as NeXTSTEP runs it: on, 8 KB pages, every access translated.
 * Identity map of what the payload touches: the vectors (64 KB at 0), the
 * I/O page, the 16 MB of RAM.  Tables at NB_TABLES.
 */
void nb_mmu030_on(const ee_u32 *crp, ee_u32 tc);
void nb_mmu040_on(ee_u32 urp, ee_u32 tc);

static void map030(void)
{
    /* TC: enable, 8 KB pages, TIA 8 bits, TIB 11 bits (8 + 11 + 13 = 32) */
    volatile ee_u32 *a = (volatile ee_u32 *)NB_TABLES;              /* 256 short descriptors */
    static const ee_u32 regions[3] = { 0x00000000, 0x02000000, 0x04000000 };
    static ee_u32 crp[2];
    int i, j;

    for (i = 0; i < 256; i++)
        a[i] = 0;                                                    /* invalid */
    for (j = 0; j < 3; j++) {
        volatile ee_u32 *b = (volatile ee_u32 *)(NB_TABLES + 0x2000 * (j + 1));
        const ee_u32 base = regions[j];

        for (i = 0; i < 2048; i++)                                   /* 16 MB of 8 KB pages */
            b[i] = (base + (ee_u32)i * 0x2000) | (j == 1 ? 0x40 : 0) | 1;  /* page; CI for I/O */
        a[base >> 24] = (ee_u32)b | 2;                               /* short table */
    }
    crp[0] = 0x7FFF0002;                                             /* no limit, short table */
    crp[1] = (ee_u32)a;
    nb_mmu030_on(crp, 0x80D08B00);
}

static void map040(void)
{
    /* TC: enable, 8 KB pages; root (7 bits) -> pointer (7 bits) -> page (5 bits);
       the root and pointer tables 512-byte aligned, the page tables 128 */
    volatile ee_u32 *root = (volatile ee_u32 *)NB_TABLES;
    ee_u32 next = NB_TABLES + 0x200 * 4;            /* the page tables after root + 3 pointer tables */
    static const ee_u32 regions[3][2] = { { 0x00000000, 0x20000 }, { 0x02000000, 0x10000 }, { 0x04000000, 0x1000000 } };
    int i, j;

    for (i = 0; i < 128; i++)
        root[i] = 0;
    for (j = 0; j < 3; j++) {
        volatile ee_u32 *ptr = (volatile ee_u32 *)(NB_TABLES + 0x200 * (j + 1));
        ee_u32 a;

        for (i = 0; i < 128; i++)
            ptr[i] = 0;
        root[regions[j][0] >> 25] = (ee_u32)ptr | 3;
        for (a = regions[j][0]; a < regions[j][0] + regions[j][1]; a += 0x40000) {
            volatile ee_u32 *pg = (volatile ee_u32 *)next;

            next += 0x80;
            for (i = 0; i < 32; i++)
                pg[i] = (a + (ee_u32)i * 0x2000) | (j == 1 ? 0x40 : 0) | 1;   /* resident; I/O serialized */
            ptr[(a >> 18) & 0x7F] = (ee_u32)pg | 3;
        }
    }
    nb_mmu040_on(NB_TABLES, 0xC000);
}

void nb_mmu_setup(void)
{
    if (!(PARAM(NB_P_FLAGS) & NB_F_MMU))
        return;
    if (PARAM(NB_P_CPU) == 68040)
        map040();
    else
        map030();
}
