/*
 * c1next -- runs the NeXT emulator (Previous) on the Z3660's core 1 from
 * AMIX: loads z3660ARM_Core_next.bin (through armbench), hands it the NeXT
 * ROM and a previous.cfg naming the disks, puts the picture into the RTG
 * overlay, starts the board's HDMI sound and passes input on.  Disk images
 * stay where they are: on the Z3660's SD card, read and written by core 0
 * for core 1 ("SD:/..."), or on AMIX, served from here ("AMIX:/...",
 * c1bk.h).  The only part that touches /dev/z3660rtg (root): a front end
 * runs it and talks to it through its standard input, as amixuae does with
 * c1uae.
 *
 *   c1next [options]
 *     -rom FILE              the NeXT's ROM: 128K Rev_2.5_v66.BIN for the 68040
 *                            machines, Rev_3.3_v74.BIN for the Turbos, 64K for the
 *                            NeXT Computer (68030)
 *     -machine M             cube030 | cube | station (default) | turbo; -color for colour
 *     -color                 NeXTstation Color (or Turbo Color)
 *     -mem MB                the NeXT's memory: 8 16 32 (default) 64
 *     -sd N PATH             SCSI disk N (0-6) is PATH on the Z3660's SD card
 *                            ("next/os42.dd": core 0 serves it, firmware with C1LD_FEAT_BLK)
 *     -hd N FILE             SCSI disk N is FILE on AMIX (served from here: slower);
 *                            FILE may be a raw disk, /dev/rdsk/cUd0s0: a Z3660 SCSI unit
 *                            whose hdf on the SD card is the NeXT's image (stock firmware);
 *                            root, or a line naming it in /etc/c1next.disks, may use one
 *     -zscsi N UNIT          SCSI disk N is the Z3660 SCSI unit UNIT (0-6: scsiUNIT in
 *                            z3660cfg.txt), that is -hd N /dev/rdsk/c<8+UNIT in hex>d0s0
 *                            (unit 0 c8d0, 1 c9d0, 2 cad0 ... 6 ced0)
 *     -cd N PATH|FILE        the same as a CD-ROM (SD card path if it starts with SD:)
 *     -ro                    the disks are not written
 *     -cfg FILE              a previous.cfg to start from (the options above win)
 *     -set SECTION.KEY=VALUE any previous.cfg setting ([System] nCpuFreq=33 is System.nCpuFreq=33)
 *     -at X Y                the picture's place on the screen (else centred)
 *     -fps N                 pictures a second at most (default 25)
 *     -volume N              0-256
 *     -core FILE             the core image (default /root/z3660ARMCores/z3660ARM_Core_next.bin)
 *     -v                     core 1's messages on stderr
 *
 * Installed setuid root (the board is root's): it maps the board and loads
 * the core as root, then runs as the caller before it opens any file; only
 * root may name another core image (-core).
 *
 * Standard input, one command a line (the front end's; also by hand):
 *   key DOWN USAGE      a USB HID usage (keyboard page) pressed (1) or released (0)
 *   mouse DX DY         motion
 *   buttons MASK        mouse buttons (1 left, 2 right, 4 middle)
 *   place X Y           the picture moves (the window moved)
 *   hide | show         the overlay off/on (window iconified ...)
 *   pause 0|1, reset (the NeXT's reset), restart (off and on), power (its power
 *   key), volume N, stop
 * End of input = stop.  A status line goes to standard output once a second:
 *   status FRAMES SPEED% UNDERRUNS DISKREADS DISKHITS STATE NEXTSTATE
 *   hang FRAMES          (once) core 1's heartbeat still for 10 s
 * Exit 3: another c1next runs the NeXT already.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include "bench.h"
#include "c1next_board.h"
#include "c1bk.h"
#include <amix/rtgdev.h>

extern int munmap();
extern int select();                    /* AMIX: in sys/time.h only for some */

#define ZZ9K_IOC            ('Z' << 8)
#define ZZ9KIOC_GETINFO     (ZZ9K_IOC | 1)
#define ZZ9KIOC_SETREG      (ZZ9K_IOC | 7)
struct zz9k_info {
    unsigned long base, board_size, fb_offset, fb_size;
    unsigned short hw_version, fw_version, product, zorro;
    unsigned short width, height, color_mode, mode;
};
struct zz9k_reg { unsigned short offset, value; };
#define FB_PHYS             0x00200000UL
#define PAGE                4096UL

#define REG_MPEG_CMD        0x2C0
#define REG_MPEG_PARAM0     0x2C8
#define REG_OVL_YSTART      0x32C
#define REG_OVL_XSTART      0x330
#define REG_OVL_WIDTH       0x334
#define REG_OVL_HEIGHT      0x338
#define REG_AUDIO_PARAM     0x1EC
#define REG_AUDIO_VAL       0x1F0
#define CMD_INIT            1
#define CMD_CLOSE           5
#define FIFO_OFF            0x07A00000UL
#define FIFO_SIZE           0x00010000UL
#define SHARED_OFF          0x07B00000UL

#define PIC_W               1120    /* the MegaPixel Display */
#define PIC_H               832

static int fd = -1, verbose, overlay_on, ovl_x, ovl_y, vs = 1, paused;
static struct zz9k_info info;
static volatile unsigned long *ctl, *c1ld, *nx, *bk;
static volatile unsigned char *nxb, *bkb;
static unsigned char *win, *bkbuf, *shared;
static unsigned long log_seen, in_head, in_tail_seen;

static struct { char path[1024]; char name[C1NX_NAME_LEN]; unsigned long size, flags; } files[C1NX_MAX_FILES];
static int nfiles;

/* the block server's files (AMIX:/ names): plain files, or raw disks
   (/dev/rdsk/...: a Z3660 SCSI unit holding the NeXT's image, opened as
   root before c1next drops root, when /etc/c1next.disks lists it) */
static struct { int fd, used, dev; unsigned long size; } bfiles[C1BK_MAX_HANDLES];
static struct { char name[1024]; int fd; unsigned long size; } pre[7];
static int npre;
static int serving, ro;

/* a raw disk's size: stat says 0 for a device, so find its last readable
   512-byte block (AMIX's off_t is 32 bits: at most 2 GB) */
static unsigned long dev_size(int dfd)
{
    static char blk[512];
    unsigned long lo = 0, hi = 0x400000UL;  /* blocks: [lo, hi) holds the end */

    if (lseek(dfd, 0L, SEEK_SET) < 0 || read(dfd, blk, 512) != 512)
        return 0;
    lo = 1;
    while (lo < hi) {                       /* the first block that cannot be read */
        unsigned long mid = lo + (hi - lo) / 2;

        if (lseek(dfd, (off_t)(mid * 512UL), SEEK_SET) == (off_t)(mid * 512UL) && read(dfd, blk, 512) == 512)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo * 512UL;
}

/* the caller (c1next is setuid root and becomes root through and through
   until it drops back to these) */
static uid_t ruid;
static gid_t rgid;

/* may this caller have DEV raw?  root, or a line of /etc/c1next.disks */
static int dev_allowed(const char *dev)
{
    FILE *f;
    char line[1100];
    int ok = 0;

    if (ruid == 0)
        return 1;
    if (!(f = fopen("/etc/c1next.disks", "r")))
        return 0;
    while (!ok && fgets(line, sizeof(line), f)) {
        line[strcspn(line, " \t\n")] = 0;
        ok = line[0] == '/' && !strcmp(line, dev);
    }
    fclose(f);
    return ok;
}

static double now(void)
{
    struct timeval tv;

    gettimeofday(&tv, 0);
    return tv.tv_sec + tv.tv_usec / 1e6;
}

static void reg32(unsigned off, unsigned long v)
{
    struct zz9k_reg r;

    r.offset = off;
    r.value = (unsigned short)(v >> 16);
    ioctl(fd, ZZ9KIOC_SETREG, &r);
    r.offset = off + 2;
    r.value = (unsigned short)v;
    ioctl(fd, ZZ9KIOC_SETREG, &r);
}

static void *map(unsigned long off, unsigned long len)
{
    void *p = mmap(0, (size_t)len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(off - FB_PHYS));

    return p == (void *)-1 ? NULL : p;
}

/* core 1's messages since the last look */
static void show_log(void)
{
    unsigned long head = nx[C1NX_W_LOG_HEAD];

    if (head - log_seen > C1NX_LOG_LEN)
        log_seen = head - C1NX_LOG_LEN;
    for (; log_seen != head; log_seen++)
        if (verbose)
            fputc(nxb[C1NX_LOG_OFF + log_seen % C1NX_LOG_LEN], stderr);
}

static void show_sample_to(FILE *f)
{
    int k;

    if (!nx[C1NX_W_SAMPLE])
        return;
    fprintf(f, "c1next: core 1 sample %lu: pc %08lx lr %08lx sp %08lx stack",
            nx[C1NX_W_SAMPLE], nx[C1NX_W_SAMPLE + 1], nx[C1NX_W_SAMPLE + 2], nx[C1NX_W_SAMPLE + 3]);
    for (k = C1NX_W_SAMPLE + 4; k < C1NX_W_SAMPLE_END && nx[k]; k++)
        fprintf(f, " %08lx", nx[k]);
    fprintf(f, "\n");
    fflush(f);
}

/* a command, and its end (core 1 clears it); polls slowly: 68k reads of
   board memory stall core 0 */
static long command(unsigned long cmd, unsigned long arg, double timeout)
{
    double t0 = now();

    nx[C1NX_W_ARG] = arg;
    nx[C1NX_W_CMD] = cmd;
    while (nx[C1NX_W_CMD] != C1NX_CMD_NONE) {
        if (now() - t0 > timeout)
            return -100;
        usleep(20000);
    }
    return (long)nx[C1NX_W_RESULT];
}

/* the core: running and idle, else (re)loaded through armbench */
static int core_ready(const char *core)
{
    char cmd[1200];
    double t0;

    if (nx[C1NX_W_MAGIC] == C1NX_MAGIC && nx[C1NX_W_STATE] == C1NX_IDLE && ctl[W_STATE] == HB_IDLE)
        return 0;
    sprintf(cmd, "/opt/amix/bin/armbench %s %s", ctl[W_MAGIC] == HB_MAGIC_READY ? "-reload" : "-load", core);
    if (verbose)
        fprintf(stderr, "c1next: %s\n", cmd);
    if (system(cmd) != 0) {
        fprintf(stderr, "c1next: %s failed\n", cmd);
        return -1;
    }
    for (t0 = now(); nx[C1NX_W_MAGIC] != C1NX_MAGIC; usleep(50000))
        if (now() - t0 > 10.0) {
            fprintf(stderr, "c1next: the core did not come up (stage %lu)\n", ctl[W_STAGE]);
            return -1;
        }
    log_seen = nx[C1NX_W_LOG_HEAD];
    return 0;
}

/* a file for core 1's memory: by NAME, from PATH or (PATH NULL) from TEXT */
static int add_file(const char *name, const char *path, unsigned long size)
{
    if (nfiles == C1NX_MAX_FILES)
        return -1;
    strncpy(files[nfiles].name, name, C1NX_NAME_LEN - 1);
    if (path)
        strncpy(files[nfiles].path, path, sizeof(files[nfiles].path) - 1);
    files[nfiles].size = size;
    files[nfiles].flags = 0;
    return nfiles++;
}

static int upload(int i, const char *text)
{
    FILE *f = NULL;
    unsigned long off = 0, n;
    int k;

    if (!text && !(f = fopen(files[i].path, "rb"))) {
        perror(files[i].path);
        return -1;
    }
    for (k = 0; k < C1NX_NAME_LEN; k++)
        nxb[C1NX_NAMES_OFF + i * C1NX_NAME_LEN + k] = (unsigned char)files[i].name[k];
    nx[C1NX_W_FILES + i * 3] = files[i].size;
    nx[C1NX_W_FILES + i * 3 + 1] = files[i].flags;
    do {
        n = files[i].size - off < C1NX_WIN_SIZE ? files[i].size - off : C1NX_WIN_SIZE;
        if (text)
            memcpy(win, text + off, (size_t)n);
        else if (fread(win, 1, (size_t)n, f) != (size_t)n) {
            fprintf(stderr, "c1next: %s: short read\n", files[i].path);
            fclose(f);
            return -1;
        }
        nx[C1NX_W_CHUNK_FILE] = (unsigned long)i;
        nx[C1NX_W_CHUNK_OFF] = off;
        nx[C1NX_W_CHUNK_LEN] = n;
        if (command(C1NX_CMD_CHUNK, 0, 10.0) != 0) {
            fprintf(stderr, "c1next: core 1 refused %s (err %lu)\n", files[i].name, nx[C1NX_W_ERR]);
            if (f)
                fclose(f);
            return -1;
        }
        off += n;
    } while (off < files[i].size);
    if (f)
        fclose(f);
    return 0;
}

/* --- the block server for AMIX:/ names (c1bk.h): one request a call --- */
static unsigned long bk_last;

static int bk_serve(void)
{
    unsigned long req, op, h;
    long st = 0;
    char name[C1BK_NAME_LEN];
    int i;

    if (bk[C1BK_W_MAGIC] != C1BK_MAGIC || bk[C1BK_W_TARGET] != C1BK_TARGET_AMIX)
        return 0;
    req = bk[C1BK_W_REQ];
    if (req == bk[C1BK_W_ACK] || req == bk_last)
        return 0;
    op = bk[C1BK_W_OP];
    h = bk[C1BK_W_HANDLE];
    for (i = 0; i < C1BK_NAME_LEN - 1; i++)
        if (!(name[i] = (char)bkb[C1BK_NAME_OFF + i]))
            break;
    name[i] = 0;
    switch (op) {
    case C1BK_OP_OPEN:
    case C1BK_OP_SIZE: {
        struct stat s;
        int wr = op == C1BK_OP_OPEN && bk[C1BK_W_ARG] && !ro, k, p;
        unsigned long size;

        for (p = 0; p < npre && strcmp(pre[p].name, name); p++)
            ;
        if (p < npre)
            size = pre[p].size;
        else if (stat(name, &s) < 0) {
            st = C1BK_E_NOENT;
            break;
        } else
            size = (unsigned long)s.st_size;
        bk[C1BK_W_RES_SIZE_HI] = 0;
        bk[C1BK_W_RES_SIZE_LO] = size;
        if (op == C1BK_OP_SIZE)
            break;
        for (i = 0; i < C1BK_MAX_HANDLES && bfiles[i].used; i++)
            ;
        if (i == C1BK_MAX_HANDLES) {
            st = C1BK_E_NOMEM;
            break;
        }
        if (p < npre)
            k = dup(pre[p].fd);
        else
            k = open(name, wr ? O_RDWR : O_RDONLY);
        if (k < 0) {
            st = C1BK_E_NOENT;
            break;
        }
        bfiles[i].fd = k;
        bfiles[i].dev = p < npre;
        bfiles[i].size = size;
        bfiles[i].used = 1;
        bk[C1BK_W_RES_HANDLE] = (unsigned long)i;
        if (verbose)
            fprintf(stderr, "c1next: serving %s (%lu bytes%s%s)\n", name, size, bfiles[i].dev ? ", raw disk" : "",
                    wr ? "" : ", read only");
        break;
    }
    case C1BK_OP_CLOSE:
    case C1BK_OP_SYNC:
    case C1BK_OP_READ:
    case C1BK_OP_WRITE: {
        unsigned long off = bk[C1BK_W_OFF_LO], len = bk[C1BK_W_LEN];

        if (h >= C1BK_MAX_HANDLES || !bfiles[h].used) {
            st = C1BK_E_BADF;
            break;
        }
        if (op == C1BK_OP_CLOSE) {
            close(bfiles[h].fd);
            bfiles[h].used = 0;
            break;
        }
        if (op == C1BK_OP_SYNC)
            break;                  /* write() went to the file or the raw disk already */
        if (bk[C1BK_W_OFF_HI] || len > C1BK_BUF_SIZE || off > 0x7FFFFFFFUL) {   /* AMIX: 32-bit off_t */
            st = C1BK_E_INVAL;
            break;
        }
        if (bfiles[h].dev && ((off | len) & 511)) {     /* a raw disk: whole blocks only */
            st = C1BK_E_INVAL;
            break;
        }
        if (lseek(bfiles[h].fd, (off_t)off, SEEK_SET) != (off_t)off) {
            st = C1BK_E_IO;
            break;
        }
        if (op == C1BK_OP_READ) {
            long r = (long)read(bfiles[h].fd, bkbuf, (size_t)len);

            if (r < 0)
                st = C1BK_E_IO;
            else
                bk[C1BK_W_RES_LEN] = (unsigned long)r;
        } else if (ro)
            st = C1BK_E_ROFS;
        else {
            long r = (long)write(bfiles[h].fd, bkbuf, (size_t)len);

            if (r < 0)
                st = C1BK_E_IO;
            else
                bk[C1BK_W_RES_LEN] = (unsigned long)r;
        }
        break;
    }
    default:
        st = C1BK_E_INVAL;
    }
    bk[C1BK_W_STATUS] = (unsigned long)st;
    bk[C1BK_W_SERVED] = bk[C1BK_W_SERVED] + 1;
    bk_last = req;
    bk[C1BK_W_ACK] = req;
    return 1;
}

/* the overlay: on as glshow, zzgl and c1uae do it (place before and after INIT) */
static void place(int x, int y)
{
    const int w = PIC_W, h = PIC_H;

    if (x + w > info.width)
        x = info.width - w;
    if (y + h > info.height)
        y = info.height - h;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    ovl_x = x;
    ovl_y = y;
    reg32(REG_OVL_XSTART, (unsigned long)x);
    reg32(REG_OVL_YSTART, (unsigned long)y);
    reg32(REG_OVL_WIDTH, (unsigned long)(w > info.width ? info.width : w));
    reg32(REG_OVL_HEIGHT, (unsigned long)(h > info.height ? info.height : h));
    nx[C1NX_W_OVL_ROW0] = (unsigned long)(y / vs);
}

static void overlay(int on)
{
    if (on && !overlay_on) {
        vs = info.width >= 1600 && !(c1ld[C1LD_W_MAGIC] == C1LD_MAGIC && (c1ld[C1LD_W_FEAT] & C1LD_FEAT_OVL_FETCH)) ? 2 : 1;
        nx[C1NX_W_OVL_MAXW] = (unsigned long)(PIC_W > info.width ? info.width : PIC_W);
        nx[C1NX_W_OVL_MAXH] = (unsigned long)(PIC_H > info.height ? info.height : PIC_H);
        nx[C1NX_W_OVL_PITCH] = (unsigned long)info.width * 4;
        place(ovl_x, ovl_y);
        memset(shared, 0, 96);
        reg32(REG_MPEG_PARAM0 + 0, info.base + SHARED_OFF);
        reg32(REG_MPEG_PARAM0 + 4, info.base);
        reg32(REG_MPEG_PARAM0 + 8, FIFO_SIZE);
        reg32(REG_MPEG_PARAM0 + 12, FIFO_OFF);
        reg32(REG_MPEG_CMD, CMD_INIT);
        usleep(100000);
        place(ovl_x, ovl_y);
        overlay_on = 1;
    } else if (!on && overlay_on) {
        nx[C1NX_W_OVL_PITCH] = 0;       /* core 1 stops drawing first */
        usleep(100000);
        reg32(REG_MPEG_CMD, CMD_CLOSE);
        overlay_on = 0;
    }
}

static void event(unsigned long e)
{
    if (in_head - in_tail_seen >= C1NX_IN_N - 8) {
        in_tail_seen = nx[C1NX_W_IN_TAIL];      /* only when it might be full */
        if (in_head - in_tail_seen >= C1NX_IN_N - 1)
            return;                             /* core 1 is not reading: dropped */
    }
    ((volatile unsigned long *)(nxb + C1NX_IN_OFF))[in_head % C1NX_IN_N] = e;
    in_head++;
    nx[C1NX_W_IN_HEAD] = in_head;
}

/* one line from the front end; returns 1 for stop */
static int line(char *s)
{
    long a = 0, b = 0;
    char w[16];

    if (sscanf(s, "%15s %ld %ld", w, &a, &b) < 1)
        return 0;
    if (!strcmp(w, "key"))
        event((unsigned long)C1NX_EV_KEY << 24 | (unsigned long)(a != 0) << 16 | ((unsigned long)b & 0xFFFF));
    else if (!strcmp(w, "mouse"))
        event((unsigned long)C1NX_EV_MOUSE << 24 | ((unsigned long)a & 0xFFF) << 12 | ((unsigned long)b & 0xFFF));
    else if (!strcmp(w, "buttons"))
        event((unsigned long)C1NX_EV_BUTTONS << 24 | ((unsigned long)a & 7));
    else if (!strcmp(w, "place")) {
        if (overlay_on)
            place((int)a, (int)b);
        else
            ovl_x = (int)a, ovl_y = (int)b;
    } else if (!strcmp(w, "hide"))
        overlay(0);
    else if (!strcmp(w, "show"))
        overlay(1);
    else if (!strcmp(w, "pause")) {
        paused = a != 0;
        command(C1NX_CMD_PAUSE, (unsigned long)a, 2.0);
    } else if (!strcmp(w, "reset"))
        command(C1NX_CMD_RESET, 0, 2.0);
    else if (!strcmp(w, "restart"))
        command(C1NX_CMD_RESET, 1, 2.0);
    else if (!strcmp(w, "power"))
        command(C1NX_CMD_POWER, 0, 2.0);
    else if (!strcmp(w, "volume"))
        nx[C1NX_W_VOLUME] = (unsigned long)a;
    else if (!strcmp(w, "stop"))
        return 1;
    return 0;
}

static volatile int got_signal;
static void on_signal(int s)
{
    (void)s;
    got_signal = 1;
}

static void usage(void)
{
    fprintf(stderr, "usage: c1next -rom ROM [-machine cube030|cube|station|turbo] [-color] [-mem MB]\n"
                    "              [-sd N PATH] [-hd N FILE] [-zscsi N UNIT] [-cd N PATH|FILE] [-ro] [-cfg FILE]\n"
                    "              [-set SECTION.KEY=VALUE] [-at X Y] [-fps N] [-volume N] [-core FILE] [-v]\n");
    exit(2);
}

/* --- previous.cfg: the settings c1next makes, after the -cfg file's --- */
static char cfg[16384];
static int cfg_len;

static void cfg_add(const char *s)
{
    int n = (int)strlen(s);

    if (cfg_len + n < (int)sizeof(cfg) - 1) {
        memcpy(cfg + cfg_len, s, (size_t)n);
        cfg_len += n;
        cfg[cfg_len] = 0;
    }
}

/* Previous (cfgopts.c) reads only the FIRST [section] header's lines, up to
   the next header, and a later line beats an earlier one: so a key goes at
   the end of its section's first block, and a new section at the end */
static void cfg_set(const char *section, const char *key, const char *value)
{
    char hdr[80], line[1400];
    char *p = cfg, *end;
    int n, h;

    sprintf(hdr, "[%s]", section);
    h = (int)strlen(hdr);
    sprintf(line, "%s = %.1300s\n", key, value);
    n = (int)strlen(line);
    for (;;) {
        if (!strncmp(p, hdr, (size_t)h) && (p[h] == '\n' || p[h] == '\r' || p[h] == ' '))
            break;
        p = strchr(p, '\n');
        if (!p)
            break;
        p++;
    }
    if (!p || !*p) {
        if (cfg_len && cfg[cfg_len - 1] != '\n')
            cfg_add("\n");
        cfg_add(hdr);
        cfg_add("\n");
        cfg_add(line);
        return;
    }
    /* the end of this block: the next line starting with '[', or the end */
    end = strchr(p, '\n');
    while (end && end[1] && end[1] != '[')
        end = strchr(end + 1, '\n');
    end = end ? end + 1 : cfg + cfg_len;
    if (end > cfg + cfg_len)
        end = cfg + cfg_len;
    if (cfg_len + n >= (int)sizeof(cfg) - 1)
        return;
    if (end == cfg + cfg_len && cfg_len && cfg[cfg_len - 1] != '\n') {
        cfg_add("\n");
        end = cfg + cfg_len;
    }
    memmove(end + n, end, (size_t)(cfg + cfg_len - end) + 1);
    memcpy(end, line, (size_t)n);
    cfg_len += n;
}

int main(int argc, char **argv)
{
    const char *core = "/root/z3660ARMCores/z3660ARM_Core_next.bin", *rom = NULL, *machine = "station";
    const char *disk[7] = { 0 }, *sets[32], *cfgfile = NULL;
    int dtype[7] = { 0 }, nsets = 0, color = 0, mem = 32, fps = 25, i, rf, cf;
    long volume = 256;
    char text[C1NX_TEXT_LEN], b[1400], romname[C1NX_NAME_LEN];
    double last_status = 0;
    ruid = getuid();
    rgid = getgid();
    unsigned long last_hb = ~0UL;
    int ret = 0, dead = 0, in_dead = 0;
    struct stat st;

    ovl_x = ovl_y = -1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-rom") && i + 1 < argc) rom = argv[++i];
        else if (!strcmp(argv[i], "-machine") && i + 1 < argc) machine = argv[++i];
        else if (!strcmp(argv[i], "-color")) color = 1;
        else if (!strcmp(argv[i], "-mem") && i + 1 < argc) mem = atoi(argv[++i]);
        else if ((!strcmp(argv[i], "-sd") || !strcmp(argv[i], "-hd") || !strcmp(argv[i], "-cd")) && i + 2 < argc) {
            const int n = atoi(argv[i + 1]);
            static char names[7][1100];

            if (n < 0 || n > 6)
                usage();
            if (!strcmp(argv[i], "-sd") || !strncmp(argv[i + 2], "SD:", 3)) {
                const char *p = argv[i + 2];

                if (!strncmp(p, "SD:", 3))
                    p += 3;
                while (*p == '/')
                    p++;
                sprintf(names[n], "SD:/%.1000s", p);
            } else
                sprintf(names[n], "AMIX:%.1000s", argv[i + 2]);
            disk[n] = names[n];
            dtype[n] = !strcmp(argv[i], "-cd") ? 2 : 1;     /* SD_HARDDISK 1, SD_CD 2 */
            i += 2;
        }
        else if (!strcmp(argv[i], "-zscsi") && i + 2 < argc) {
            /* SCSI disk N is the Z3660 SCSI unit UNIT (an hdf on the SD card,
               stock firmware): AMIX's z3660scsi names unit u c<8+u in hex>d0 (cad0 = unit 2) */
            const int n = atoi(argv[i + 1]), u = atoi(argv[i + 2]);
            static char znames[7][40];

            if (n < 0 || n > 6 || u < 0 || u > 6)
                usage();
            sprintf(znames[n], "AMIX:/dev/rdsk/c%xd0s0", 8 + u);
            disk[n] = znames[n];
            dtype[n] = 1;
            i += 2;
        }
        else if (!strcmp(argv[i], "-ro")) ro = 1;
        else if (!strcmp(argv[i], "-cfg") && i + 1 < argc) cfgfile = argv[++i];
        else if (!strcmp(argv[i], "-set") && i + 1 < argc && nsets < 32) sets[nsets++] = argv[++i];
        else if (!strcmp(argv[i], "-at") && i + 2 < argc) { ovl_x = atoi(argv[i + 1]); ovl_y = atoi(argv[i + 2]); i += 2; }
        else if (!strcmp(argv[i], "-fps") && i + 1 < argc) fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-volume") && i + 1 < argc) volume = atol(argv[++i]);
        else if (!strcmp(argv[i], "-core") && i + 1 < argc) core = argv[++i];
        else if (!strcmp(argv[i], "-v")) verbose = 1;
        else usage();
    }
    if (!rom)
        usage();
    if ((fd = rtgdev_open(RTGDEV_Z3660, O_RDWR, 0)) < 0 || ioctl(fd, ZZ9KIOC_GETINFO, &info) < 0) {
        rtgdev_perror("c1next", RTGDEV_Z3660);
        return 1;
    }
    ctl = (volatile unsigned long *)map(HB_CTL_OFF, PAGE);
    c1ld = (volatile unsigned long *)map(C1LD_OFF, PAGE);
    nx = (volatile unsigned long *)map(C1NX_OFF, PAGE);
    bk = (volatile unsigned long *)map(C1BK_OFF, PAGE);
    win = (unsigned char *)map(C1NX_WIN_OFF, C1NX_WIN_SIZE);
    bkbuf = (unsigned char *)map(C1BK_BUF_OFF, C1BK_BUF_SIZE);
    shared = (unsigned char *)map(SHARED_OFF, PAGE);
    if (!ctl || !c1ld || !nx || !bk || !win || !bkbuf || !shared) {
        perror("c1next: mmap (needs a ZZ9K_MAP_BOARD kernel)");
        return 1;
    }
    nxb = (volatile unsigned char *)nx;
    bkb = (volatile unsigned char *)bk;
    if (ovl_x < 0) {
        ovl_x = (info.width - PIC_W) / 2;
        ovl_y = (info.height - PIC_H) / 2;
    }
    if (ruid != 0 && strcmp(core, "/root/z3660ARMCores/z3660ARM_Core_next.bin")) {
        fprintf(stderr, "c1next: -core is for root only\n");
        return 2;
    }
    putenv("PATH=/bin:/usr/bin:/opt/amix/bin");
    putenv("IFS= \t\n");
    /* one NeXT at a time: another c1next that still lives keeps it */
    if (nx[C1NX_W_MAGIC] == C1NX_MAGIC && nx[C1NX_W_OWNER] && nx[C1NX_W_OWNER] != (unsigned long)getpid() &&
        (nx[C1NX_W_STATE] == C1NX_RUNNING || nx[C1NX_W_STATE] == C1NX_LOADING) &&
        kill((pid_t)nx[C1NX_W_OWNER], 0) == 0) {
        fprintf(stderr, "c1next: the NeXT is already running (c1next %lu)\n", nx[C1NX_W_OWNER]);
        return 3;
    }
    for (i = 0; i < 7; i++)
        if (disk[i] && !strncmp(disk[i], "SD:", 3) &&
            !(c1ld[C1LD_W_MAGIC] == C1LD_MAGIC && (c1ld[C1LD_W_FEAT] & C1LD_FEAT_BLK))) {
            fprintf(stderr, "c1next: %s: this Z3660 firmware does not serve the SD card to core 1 "
                            "(no C1LD_FEAT_BLK): update it, or give the image as -hd %d FILE\n", disk[i], i);
            return 1;
        }
    /* armbench runs through /bin/sh, which drops a set-user-id root back to the
       caller: be root all the way (real ids too) until the drop below */
    if (geteuid() == 0 && (setgid(0) < 0 || setuid(0) < 0)) {
        perror("c1next: setuid 0");
        return 1;
    }
    if (core_ready(core) < 0)
        return 1;
    nx[C1NX_W_OWNER] = (unsigned long)getpid();
    /* raw disks (-hd N /dev/rdsk/...): opened now, as root, if allowed */
    for (i = 0; i < 7; i++) {
        const char *dev = disk[i] && !strncmp(disk[i], "AMIX:/dev/", 10) ? disk[i] + 5 : NULL;
        int k;

        if (!dev)
            continue;
        if (!dev_allowed(dev)) {
            fprintf(stderr, "c1next: %s: a raw disk needs root, or a line naming it in /etc/c1next.disks\n", dev);
            return 1;
        }
        if ((k = open(dev, ro || dtype[i] == 2 ? O_RDONLY : O_RDWR)) < 0) {
            perror(dev);
            return 1;
        }
        {   /* never an Amiga/AMIX disk (an RDB in block 0) for a user: the root disk is one */
            static char b0[512];

            if (ruid != 0 && read(k, b0, 512) == 512 &&
                (!memcmp(b0, "RDSK", 4) || !memcmp(b0, "rdsk", 4))) {   /* AMIX writes it in lower case */
                fprintf(stderr, "c1next: %s holds an Amiga or AMIX disk (RDSK), not a NeXT image: refused\n", dev);
                return 1;
            }
        }
        strncpy(pre[npre].name, dev, sizeof(pre[npre].name) - 1);
        pre[npre].fd = k;
        pre[npre].size = dev_size(k);
        fprintf(stderr, "c1next: %s: raw disk, %lu bytes\n", dev, pre[npre].size);
        if (!pre[npre].size) {
            fprintf(stderr, "c1next: %s: cannot read it\n", dev);
            return 1;
        }
        npre++;
    }
    /* from here on as the caller: the files are theirs */
    if (setgid(rgid) < 0 || setuid(ruid) < 0) {
        perror("c1next: setuid");
        return 1;
    }

    /* the ROM, then previous.cfg naming it and the disks */
    if (stat(rom, &st) < 0 || (st.st_size != 65536 && st.st_size != 131072)) {
        fprintf(stderr, "c1next: %s: %s\n", rom, stat(rom, &st) < 0 ? strerror(errno) : "not a NeXT ROM (64K or 128K)");
        return 1;
    }
    sprintf(romname, "/roms/%.100s", strrchr(rom, '/') ? strrchr(rom, '/') + 1 : rom);
    rf = add_file(romname, rom, (unsigned long)st.st_size);
    if (cfgfile) {
        FILE *f = fopen(cfgfile, "r");
        size_t n;

        if (!f) {
            perror(cfgfile);
            return 1;
        }
        n = fread(cfg, 1, sizeof(cfg) - 4096, f);
        fclose(f);
        cfg_len = (int)n;
        cfg[cfg_len] = 0;
    }
    cfg_set("ConfigDialog", "bShowConfigDialogAtStartup", "FALSE");
    {
        /* MACHINETYPE: NEXT_CUBE030 0, NEXT_CUBE040 1, NEXT_STATION 2 */
        const int type = !strcmp(machine, "cube030") ? 0 : !strcmp(machine, "cube") ? 1 : 2;
        const int turbo = !strcmp(machine, "turbo");

        sprintf(b, "%d", type);
        cfg_set("System", "nMachineType", b);
        cfg_set("System", "bColor", color ? "TRUE" : "FALSE");
        cfg_set("System", "bTurbo", turbo ? "TRUE" : "FALSE");
        cfg_set("System", "nCpuLevel", type == 0 ? "3" : "4");
        cfg_set("System", "nCpuFreq", type == 0 ? "25" : turbo ? "33" : "25");
        cfg_set("System", "n_FPUType", type == 0 ? "68882" : "68040");
        cfg_set("System", "bMMU", "TRUE");
        cfg_set("System", "nSCSI", type == 0 ? "0" : "1");
        cfg_set("System", "nRTC", turbo ? "1" : "0");
        cfg_set("System", "bNBIC", type == 2 ? "FALSE" : "TRUE");
        cfg_set("System", "bADB", "FALSE");
        cfg_set("ROM", type == 0 ? "szRom030FileName" : turbo ? "szRomTurboFileName" : "szRom040FileName", romname);
        for (i = 0; i < 4; i++) {
            const int bank = mem >= 64 ? 16 : mem >= 32 ? 8 : mem >= 16 ? 4 : 2;

            sprintf(b, "%d", bank);
            sprintf(text, "nMemoryBankSize%d", i);
            cfg_set("Memory", text, b);
        }
    }
    for (i = 0; i < 7; i++) {
        if (!disk[i])
            continue;
        sprintf(text, "szImageName%d", i);
        cfg_set("HardDisk", text, disk[i]);
        sprintf(text, "nDeviceType%d", i);
        sprintf(b, "%d", dtype[i]);
        cfg_set("HardDisk", text, b);
        sprintf(text, "bDiskInserted%d", i);
        cfg_set("HardDisk", text, "TRUE");
        sprintf(text, "bWriteProtected%d", i);
        cfg_set("HardDisk", text, ro || dtype[i] == 2 ? "TRUE" : "FALSE");
        if (!strncmp(disk[i], "AMIX:", 5))
            serving = 1;
    }
    cfg_set("Boot", "nBootDevice", "1");    /* BOOT_SCSI */
    cfg_set("Sound", "bEnableSound", "TRUE");
    cfg_set("Ethernet", "bEthernetConnected", "FALSE");
    for (i = 0; i < nsets; i++) {
        const char *dot = strchr(sets[i], '.'), *eq = strchr(sets[i], '=');
        char sec[64], key[64];

        if (!dot || !eq || dot > eq || dot - sets[i] >= 64 || eq - dot - 1 >= 64)
            usage();
        sprintf(sec, "%.*s", (int)(dot - sets[i]), sets[i]);
        sprintf(key, "%.*s", (int)(eq - dot - 1), dot + 1);
        cfg_set(sec, key, eq + 1);
    }
    cf = add_file("/previous.cfg", NULL, (unsigned long)cfg_len);
    if (rf < 0 || cf < 0 || upload(rf, NULL) < 0 || upload(cf, cfg) < 0)
        return 1;
    sprintf(text, "opt=fps=%d\ncfg=/previous.cfg\n", fps);
    for (i = 0; i <= (int)strlen(text); i++)
        nxb[C1NX_TEXT_OFF + i] = (unsigned char)text[i];
    nx[C1NX_W_VOLUME] = (unsigned long)volume;
    nx[C1NX_W_OVL_FPS] = (unsigned long)fps;
    in_head = in_tail_seen = 0;
    nx[C1NX_W_IN_HEAD] = 0;
    nx[C1NX_W_IN_TAIL] = 0;

    /* sound: the HDMI ring's DMA, as vplay starts it */
    reg32(REG_AUDIO_PARAM, 0);
    reg32(REG_AUDIO_VAL, C1NX_HDMI_OFF);
    usleep(100000);
    overlay(1);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    nx[C1NX_W_CMD] = C1NX_CMD_START;
    /*
     * The loop: the front end's lines, the block requests for AMIX:/ disks
     * (every 10 ms while there are some, the 68k's reads of board memory
     * stall core 0: only then), and once a second the status line, the
     * core's log and the checks for a dead core.
     */
    for (;;) {
        fd_set rs;
        struct timeval tv;
        char buf[256];
        int n;

        if (got_signal)
            break;
        FD_ZERO(&rs);
        if (!in_dead)
            FD_SET(0, &rs);
        tv.tv_sec = 0;
        tv.tv_usec = serving ? 10000 : 200000;
        n = select(in_dead ? 0 : 1, &rs, NULL, NULL, &tv);
        if (n < 0 && errno != EINTR) {
            fprintf(stderr, "c1next: select on the front end's pipe: %s; no more input\n", strerror(errno));
            in_dead = 1;
        } else if (n > 0 && FD_ISSET(0, &rs)) {
            if (!fgets(buf, sizeof(buf), stdin) || line(buf))
                break;
        }
        if (serving)
            while (bk_serve())      /* a burst: NeXTSTEP reads on while it boots */
                ;
        if (now() - last_status >= 1.0) {
            unsigned long s = nx[C1NX_W_STATE], hb = ctl[W_HEARTBEAT];

            last_status = now();
            printf("status %lu %lu %lu %lu %lu %lu %lu\n", nx[C1NX_W_FRAMES], nx[C1NX_W_SPEED],
                   nx[C1NX_W_UNDERRUNS], nx[C1NX_W_DISK_READS], nx[C1NX_W_DISK_HITS], s, nx[C1NX_W_NEXT_STATE]);
            fflush(stdout);
            show_log();
            if (s == C1NX_FAILED || ctl[W_FAULT]) {
                fprintf(stderr, "c1next: core 1 failed (err %lu, fault %lu at pc %08lx addr %08lx)\n",
                        nx[C1NX_W_ERR], ctl[W_FAULT], ctl[W_FAULT_PC], ctl[W_FAULT_ADDR]);
                show_sample_to(stderr);
                ret = 1;
                break;
            }
            if (s == C1NX_STOPPED)
                break;
            if (hb == last_hb && !paused) {
                if (++dead == 10) {
                    printf("hang %lu\n", nx[C1NX_W_FRAMES]);
                    fflush(stdout);
                    fprintf(stderr, "c1next: core 1 does not answer: heartbeat %lu still for 10 s (state %lu, "
                            "stage %lu)\n", hb, s, ctl[W_STAGE]);
                    show_sample_to(stderr);
                }
            } else
                dead = 0;
            last_hb = hb;
        }
    }
    if (nx[C1NX_W_STATE] == C1NX_RUNNING) {
        nx[C1NX_W_CMD] = C1NX_CMD_STOP;
        for (i = 0; i < 250 && nx[C1NX_W_STATE] == C1NX_RUNNING; i++) {
            if (serving)
                bk_serve();         /* core 1 closes its files as it stops */
            usleep(20000);
        }
    }
    for (i = 0; i < C1BK_MAX_HANDLES; i++)
        if (bfiles[i].used)
            close(bfiles[i].fd);
    overlay(0);
    show_log();
    nx[C1NX_W_OWNER] = 0;
    return ret;
}
