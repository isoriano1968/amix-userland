/*
 * c1file.c -- the NeXT's disk images on core 1.
 *
 * Previous reads and writes its images through file.c's File_Open(),
 * File_Read(), File_Write(), File_Length() and File_Close() (scsi.c, mo.c,
 * floppy.c).  The image is linked with --wrap for each: a name on a volume
 * core 1 does not hold, "SD:/..." (the board's SD card, served by core 0)
 * or "AMIX:/..." (served by c1next), becomes a block file (c1bk.h); any
 * other name goes to file.c, whose stdio is over the files in memory
 * (c1_syscalls.c: the ROM, previous.cfg, small images).
 *
 * A block file is read in 64 KB pieces kept in a cache (C1F_CACHE_MB,
 * 16 MB): NeXTSTEP reads a sector at a time, and each request to the
 * server is a round trip through core 0's main loop.  Writes go through
 * at once (the server writes them to the card) and into the cache.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "c1next.h"
#include "c1bk.h"
#include "c1next_board.h"
#include "bench.h"

#define PIECE           0x10000u        /* 64 KB */
#define C1F_CACHE_MB    16
#define NPIECES         (C1F_CACHE_MB * 1024u * 1024u / PIECE)
#define MAX_BF          4

/* the block files: their FILE * is a pointer into bf[], which nothing but
   the wrapped functions here ever looks into */
static struct bfile {
    int used;
    int target;                         /* C1BK_TARGET_* */
    uint32_t handle;
    int64_t size;
    int writable;
} bf[MAX_BF];

static struct piece {
    struct bfile *f;
    uint32_t index;                     /* offset / PIECE */
    uint32_t len;                       /* bytes valid (the file's end) */
    uint32_t used;                      /* last use, for LRU */
    uint8_t *data;
} *pieces;
static uint32_t use_clock;
static uint32_t n_reads, n_writes, n_hits;

static volatile uint32_t *const bk = (volatile uint32_t *)(0x18000000UL + C1BK_OFF);
static volatile uint8_t *const bkbuf = (volatile uint8_t *)(0x18000000UL + C1BK_BUF_OFF);
static uint32_t req;

static uint32_t be(uint32_t v) { return __builtin_bswap32(v); }
static void bput(int w, uint32_t v) { bk[w] = be(v); }
static uint32_t bget(int w) { return be(bk[w]); }

void c1f_stats(uint32_t *reads, uint32_t *writes, uint32_t *hits)
{
    *reads = n_reads;
    *writes = n_writes;
    *hits = n_hits;
}

/* ---- the protocol ------------------------------------------------------------ */

static int target_of(const char *name, const char **path)
{
    if (!strncmp(name, "SD:", 3)) {
        *path = name + 3;
        return C1BK_TARGET_CORE0;
    }
    if (!strncmp(name, "AMIX:", 5)) {
        *path = name + 5;
        return C1BK_TARGET_AMIX;
    }
    return 0;
}

/* one request; the server's status (0 or C1BK_E_*) */
static int call(int target, int op)
{
    const uint64_t t0 = c1p_now_us();
    /* core 0 answers within its main loop's turn; c1next polls (the 68k) */
    const uint64_t limit = target == C1BK_TARGET_CORE0 ? 10000000ULL : 60000000ULL;

    if (bget(C1BK_W_MAGIC) != C1BK_MAGIC) {
        unsigned i;

        for (i = 0; i < C1BK_W_NWORDS; i++)
            bk[i] = 0;
        req = 0;
        bput(C1BK_W_MAGIC, C1BK_MAGIC);
    }
    bput(C1BK_W_TARGET, (uint32_t)target);
    bput(C1BK_W_OP, (uint32_t)op);
    bput(C1BK_W_STATUS, 0);
    __asm__ volatile("dsb" ::: "memory");
    bput(C1BK_W_REQ, ++req);
    while (bget(C1BK_W_ACK) != req) {
        if (c1p_now_us() - t0 > limit) {
            char text[80];

            snprintf(text, sizeof(text), "c1next: no answer from %s (request %u)\n",
                     target == C1BK_TARGET_CORE0 ? "core 0" : "c1next", (unsigned)req);
            c1p_log(text);
            return C1BK_E_IO;
        }
    }
    __asm__ volatile("dsb" ::: "memory");
    return (int32_t)bget(C1BK_W_STATUS);
}

static void put_name(const char *path)
{
    size_t i;

    for (i = 0; i + 1 < C1BK_NAME_LEN && path[i]; i++)
        c1p_board[C1BK_OFF + C1BK_NAME_OFF + i] = (uint8_t)path[i];
    c1p_board[C1BK_OFF + C1BK_NAME_OFF + i] = 0;
}

/* is the server there?  Core 0 says so in the loader block. */
static int served(int target)
{
    if (target == C1BK_TARGET_CORE0) {
        const volatile uint32_t *c1ld = (const volatile uint32_t *)(c1p_board + C1LD_OFF);

        return (be(c1ld[C1LD_W_FEAT]) & C1LD_FEAT_BLK) != 0;
    }
    return 1;
}

static int64_t bk_size(const char *name)
{
    const char *path;
    const int t = target_of(name, &path);

    if (!t || !served(t))
        return -1;
    put_name(path);
    if (call(t, C1BK_OP_SIZE) != 0)
        return -1;
    return (int64_t)((uint64_t)bget(C1BK_W_RES_SIZE_HI) << 32 | bget(C1BK_W_RES_SIZE_LO));
}

static int bk_io(struct bfile *f, int op, int64_t off, uint32_t len)
{
    bput(C1BK_W_HANDLE, f->handle);
    bput(C1BK_W_OFF_HI, (uint32_t)((uint64_t)off >> 32));
    bput(C1BK_W_OFF_LO, (uint32_t)off);
    bput(C1BK_W_LEN, len);
    if (call(f->target, op) != 0 || bget(C1BK_W_RES_LEN) != len)
        return -1;
    return 0;
}

/* ---- the cache ------------------------------------------------------------------ */

static struct piece *piece_for(struct bfile *f, uint32_t index)
{
    struct piece *p, *victim = NULL;
    uint32_t i, len;
    int64_t off = (int64_t)index * PIECE;

    if (!pieces) {
        pieces = calloc(NPIECES, sizeof(*pieces));
        if (!pieces)
            return NULL;
    }
    for (i = 0; i < NPIECES; i++) {
        p = &pieces[i];
        if (p->f == f && p->index == index && p->data) {
            p->used = ++use_clock;
            n_hits++;
            return p;
        }
        if (!victim || !p->f || (victim->f && p->used < victim->used))
            victim = p;
    }
    p = victim;
    if (!p->data && !(p->data = malloc(PIECE)))
        return NULL;
    len = f->size - off < PIECE ? (uint32_t)(f->size - off) : PIECE;
    p->f = NULL;
    if (bk_io(f, C1BK_OP_READ, off, len) < 0)
        return NULL;
    memcpy(p->data, (const void *)bkbuf, len);
    n_reads++;
    p->f = f;
    p->index = index;
    p->len = len;
    p->used = ++use_clock;
    return p;
}

static void forget(struct bfile *f)
{
    uint32_t i;

    if (pieces)
        for (i = 0; i < NPIECES; i++)
            if (pieces[i].f == f)
                pieces[i].f = NULL;
}

static struct bfile *ours(FILE *fp)
{
    struct bfile *f = (struct bfile *)fp;

    return f >= bf && f < bf + MAX_BF && f->used ? f : NULL;
}

/* ---- file.c's functions -------------------------------------------------------- */

FILE *__real_File_Open(const char *path, const char *mode);
FILE *__real_File_Close(FILE *fp);
bool __real_File_Read(uint8_t *data, uint32_t size, int64_t offset, FILE *fp);
bool __real_File_Write(uint8_t *data, uint32_t size, int64_t offset, FILE *fp);
int64_t __real_File_Length(const char *name);
bool __real_File_Exists(const char *name);

FILE *__wrap_File_Open(const char *path, const char *mode);
FILE *__wrap_File_Close(FILE *fp);
bool __wrap_File_Read(uint8_t *data, uint32_t size, int64_t offset, FILE *fp);
bool __wrap_File_Write(uint8_t *data, uint32_t size, int64_t offset, FILE *fp);
int64_t __wrap_File_Length(const char *name);
bool __wrap_File_Exists(const char *name);

FILE *__wrap_File_Open(const char *path, const char *mode)
{
    const char *p;
    const int t = path ? target_of(path, &p) : 0;
    const int wr = mode && (strchr(mode, '+') || strchr(mode, 'w') || strchr(mode, 'a'));
    char text[C1BK_NAME_LEN + 64];
    int i;

    if (!t)
        return __real_File_Open(path, mode);
    if (!served(t)) {
        snprintf(text, sizeof(text), "c1next: %s: the firmware does not serve SD:/ (C1LD_FEAT_BLK)\n", path);
        c1p_log(text);
        return NULL;
    }
    for (i = 0; i < MAX_BF; i++)
        if (!bf[i].used)
            break;
    if (i == MAX_BF)
        return NULL;
    put_name(p);
    bput(C1BK_W_ARG, (uint32_t)wr);
    if (call(t, C1BK_OP_OPEN) != 0) {
        snprintf(text, sizeof(text), "c1next: %s: cannot open (%d)\n", path, (int)bget(C1BK_W_STATUS));
        c1p_log(text);
        return NULL;
    }
    bf[i].used = 1;
    bf[i].target = t;
    bf[i].handle = bget(C1BK_W_RES_HANDLE);
    bf[i].size = (int64_t)((uint64_t)bget(C1BK_W_RES_SIZE_HI) << 32 | bget(C1BK_W_RES_SIZE_LO));
    bf[i].writable = wr;
    snprintf(text, sizeof(text), "c1next: %s: %lld MB%s\n", path, (long long)(bf[i].size >> 20),
             wr ? "" : ", read only");
    c1p_log(text);
    return (FILE *)&bf[i];
}

FILE *__wrap_File_Close(FILE *fp)
{
    struct bfile *f = ours(fp);

    if (!f)
        return __real_File_Close(fp);
    forget(f);
    bput(C1BK_W_HANDLE, f->handle);
    call(f->target, C1BK_OP_CLOSE);
    f->used = 0;
    return NULL;
}

void c1f_close_all(void)
{
    int i;

    for (i = 0; i < MAX_BF; i++)
        if (bf[i].used)
            __wrap_File_Close((FILE *)&bf[i]);
}

bool __wrap_File_Read(uint8_t *data, uint32_t size, int64_t offset, FILE *fp)
{
    struct bfile *f = ours(fp);

    if (!f)
        return __real_File_Read(data, size, offset, fp);
    if (!data || offset < 0 || offset + size > f->size)
        return false;
    while (size > 0) {
        const uint32_t index = (uint32_t)(offset / PIECE), at = (uint32_t)(offset % PIECE);
        struct piece *p = piece_for(f, index);
        uint32_t n;

        if (!p || at >= p->len)
            return false;
        n = p->len - at < size ? p->len - at : size;
        memcpy(data, p->data + at, n);
        data += n;
        offset += n;
        size -= n;
    }
    return true;
}

bool __wrap_File_Write(uint8_t *data, uint32_t size, int64_t offset, FILE *fp)
{
    struct bfile *f = ours(fp);
    uint32_t i;

    if (!f)
        return __real_File_Write(data, size, offset, fp);
    if (!data || !f->writable || offset < 0 || offset + size > f->size || size > C1BK_BUF_SIZE)
        return false;
    memcpy((void *)bkbuf, data, size);
    if (bk_io(f, C1BK_OP_WRITE, offset, size) < 0)
        return false;
    n_writes++;
    /* what the cache holds of it */
    if (pieces)
        for (i = 0; i < NPIECES; i++) {
            struct piece *p = &pieces[i];
            int64_t ps, pe, s, e;

            if (p->f != f)
                continue;
            ps = (int64_t)p->index * PIECE;
            pe = ps + p->len;
            s = offset > ps ? offset : ps;
            e = offset + size < pe ? offset + size : pe;
            if (s < e)
                memcpy(p->data + (s - ps), data + (s - offset), (size_t)(e - s));
        }
    return true;
}

int64_t __wrap_File_Length(const char *name)
{
    const char *p;

    if (!name || !target_of(name, &p))
        return __real_File_Length(name);
    return bk_size(name);
}

bool __wrap_File_Exists(const char *name)
{
    const char *p;

    if (!name || !target_of(name, &p))
        return __real_File_Exists(name);
    return bk_size(name) >= 0;
}
