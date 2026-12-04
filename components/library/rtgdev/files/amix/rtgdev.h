/*
 * <amix/rtgdev.h> -- which RTG boards this Amiga has, and their device nodes.
 *
 * One lookup for every program that opens an RTG board's kernel driver:
 *
 *   board         node            driver (amix-gate)     X card
 *   Z3660 RTG     /dev/z3660rtg   io/z3660rtg, major 55  z3660
 *   MNT ZZ9000    /dev/zz9000     io/zz9000,   major 49  zz9000
 *
 * A board counts when its node opens and its driver answers for a board:
 * RTGIOC_GETCAPS (amix-gate io/rtgcaps.h) names it; a driver older than
 * GETCAPS is asked ZZ9KIOC_PROBE and ZZ9KIOC_GETINFO, whose product tells a
 * Z3660 from a ZZ9000.  The board's TYPE comes from that answer, not from
 * the node's name: a kernel whose zz9000 driver has the Z3660 rows built in
 * (m6-msp and older) shows its Z3660 on /dev/zz9000, and this finds it there.
 * ENXIO/ENODEV (no driver, no board), a missing node: no board.
 *
 * Programs for the Z3660's ARM core 1 (core loaders, video, sound, soft3D,
 * crypto offload) ask for the Z3660 alone:
 *
 *   struct rtgdev r;
 *   int fd = rtgdev_open(RTGDEV_Z3660, O_RDWR, &r);    -1 + errno ENODEV
 *
 * Programs that drive any board (tools, the X server's probe) take
 * RTGDEV_ANY (the first in console order: Z3660, then ZZ9000) or list them
 * all with rtgdev_list().  RTGDEV_DEV=<node> in the environment makes that
 * node the only one looked at (tests, a board on another node).
 *
 * Header only (static functions): setuid programs and shared libraries use
 * it without linking anything.  Both compilers: GCC 14 (m68k-elf) and AMIX's
 * native GCC 2.7.2.3.  amix-userland library/rtgdev, MIT.
 */
#ifndef AMIX_RTGDEV_H
#define AMIX_RTGDEV_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/ioctl.h>

#define RTGDEV_ANY      0
#define RTGDEV_Z3660    1
#define RTGDEV_ZZ9000   2
#define RTGDEV_MAX      4               /* boards rtgdev_list() can return */

struct rtgdev {
    int type;                           /* RTGDEV_Z3660, RTGDEV_ZZ9000 */
    char dev[32];                       /* the node it answered on */
    char card[16];                      /* Xamix's card name: z3660, zz9000 */
    char board[24];                     /* the driver's name for it */
    unsigned long caps, depths, fb_size;/* RTGIOC_GETCAPS (0: an older driver) */
};

/* amix-gate io/rtgcaps.h, RTGCAPS_VERSION 1 */
#define RTGDEV_IOC_GETCAPS      (('R' << 8) | 1)
struct rtgdev_caps_ {
    unsigned short version, size;
    char board[24];
    unsigned long caps, depths, fb_size, max_width, max_height;
};
/* amix-gate io/zz9000's zz9000.h, for drivers older than GETCAPS */
#define RTGDEV_IOC_GETINFO      (('Z' << 8) | 1)
#define RTGDEV_IOC_PROBE        (('Z' << 8) | 9)
#define RTGDEV_PRODUCT_Z3660    1
struct rtgdev_info_ {
    unsigned long base, board_size, fb_offset, fb_size;
    unsigned short hw_version, fw_version, product, zorro, width, height, color_mode, mode;
};

#if defined(__GNUC__) && __GNUC__ >= 3
#define RTGDEV_FN_ static __attribute__((unused))
#else
#define RTGDEV_FN_ static
#endif

#ifdef RTGDEV_TEST
/* the unit tests replace the driver: amix-userland library/rtgdev/test */
extern int rtgdev_test_ioctl(int, int, void *);
#define RTGDEV_IOCTL_(fd, cmd, arg)     rtgdev_test_ioctl((fd), (cmd), (void *)(arg))
#else
#define RTGDEV_IOCTL_(fd, cmd, arg)     ioctl((fd), (cmd), (char *)(arg))
#endif

/* the nodes, in console order (RTGDEV_DIR: the unit tests' directory) */
#ifndef RTGDEV_DIR
#define RTGDEV_DIR "/dev/"
#endif
static const char *const rtgdev_nodes_[] = { RTGDEV_DIR "z3660rtg", RTGDEV_DIR "zz9000", 0 };

RTGDEV_FN_ const char *
rtgdev_card(int type)
{
    return type == RTGDEV_Z3660 ? "z3660" : type == RTGDEV_ZZ9000 ? "zz9000" : "";
}

/* fd's board into *r: 0, or -1 when the driver says there is none */
RTGDEV_FN_ int
rtgdev_ask_(int fd, const char *dev, struct rtgdev *r)
{
    struct rtgdev_caps_ c;
    struct rtgdev_info_ info;

    memset(r, 0, sizeof(*r));
    memset(&c, 0, sizeof(c));
    c.version = 1;
    c.size = sizeof(c);
    if (RTGDEV_IOCTL_(fd, RTGDEV_IOC_GETCAPS, &c) == 0) {
        c.board[sizeof(c.board) - 1] = 0;
        memcpy(r->board, c.board, sizeof(r->board) - 1);   /* both 24, c.board ended above */
        r->caps = c.caps;
        r->depths = c.depths;
        r->fb_size = c.fb_size;
        r->type = strncmp(c.board, "Z3660", 5) == 0 ? RTGDEV_Z3660 : RTGDEV_ZZ9000;
    } else if (errno == ENXIO || errno == ENODEV) {
        return -1;
    } else {                            /* a zz9000 driver older than GETCAPS */
        memset(&info, 0, sizeof(info));
        if (RTGDEV_IOCTL_(fd, RTGDEV_IOC_PROBE, 0) < 0 ||
            RTGDEV_IOCTL_(fd, RTGDEV_IOC_GETINFO, &info) < 0)
            return -1;
        r->type = info.product == RTGDEV_PRODUCT_Z3660 ? RTGDEV_Z3660 : RTGDEV_ZZ9000;
        strcpy(r->board, r->type == RTGDEV_Z3660 ? "Z3660 RTG" : "ZZ9000");
        r->fb_size = info.fb_size;
    }
    strncpy(r->dev, dev, sizeof(r->dev) - 1);
    strcpy(r->card, rtgdev_card(r->type));
    return 0;
}

/*
 * Open the board of TYPE (RTGDEV_ANY: the first) with FLAGS; *r (may be 0)
 * describes it.  The descriptor, or -1 with errno ENODEV (no such board) or
 * the open's errno for a node that exists but cannot be opened (EACCES).
 */
RTGDEV_FN_ int
rtgdev_open(int type, int flags, struct rtgdev *r)
{
    struct rtgdev me;
    const char *only = getenv("RTGDEV_DEV");
    const char *one[2];
    const char *const *n;
    int fd, err = ENODEV;

    one[0] = only;
    one[1] = 0;
    for (n = only && *only ? one : rtgdev_nodes_; *n; n++) {
        if ((fd = open(*n, flags)) < 0) {
            if (errno != ENOENT && errno != ENXIO && errno != ENODEV)
                err = errno;
            continue;
        }
        if (rtgdev_ask_(fd, *n, &me) == 0 && (type == RTGDEV_ANY || me.type == type)) {
            if (r)
                *r = me;
            return fd;
        }
        close(fd);
    }
    errno = err;
    return -1;
}

/* every board, in console order, up to MAX: their number (0: none) */
RTGDEV_FN_ int
rtgdev_list(struct rtgdev *v, int max)
{
    const char *only = getenv("RTGDEV_DEV");
    const char *one[2];
    const char *const *n;
    int fd, i, k = 0;

    one[0] = only;
    one[1] = 0;
    for (n = only && *only ? one : rtgdev_nodes_; *n && k < max; n++) {
        if ((fd = open(*n, O_RDONLY)) < 0)
            continue;
        if (rtgdev_ask_(fd, *n, &v[k]) == 0) {
            for (i = 0; i < k && v[i].type != v[k].type; i++)
                ;
            if (i == k)                 /* one board per type */
                k++;
        }
        close(fd);
    }
    return k;
}

/* the node of the board of TYPE, "" when there is none */
RTGDEV_FN_ const char *
rtgdev_node(int type)
{
    static struct rtgdev r;
    int fd = rtgdev_open(type, O_RDONLY, &r);

    if (fd < 0)
        return "";
    close(fd);
    return r.dev;
}

/* "WHO: no Z3660 RTG board" (ENODEV) or the open's error, on stderr */
RTGDEV_FN_ void
rtgdev_perror(const char *who, int type)
{
    const int e = errno;
    const char *what = type == RTGDEV_Z3660 ? "Z3660 RTG" : type == RTGDEV_ZZ9000 ? "ZZ9000" : "RTG";

    if (e == ENODEV)
        fprintf(stderr, "%s%sno %s board (rtgls lists the boards)\n", who ? who : "", who ? ": " : "", what);
    else
        fprintf(stderr, "%s%s%s board: %s\n", who ? who : "", who ? ": " : "", what, strerror(e));
    errno = e;
}

#endif /* AMIX_RTGDEV_H */
