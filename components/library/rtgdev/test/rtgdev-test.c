/*
 * rtgdev-test -- unit tests of <amix/rtgdev.h> on the build host: the nodes
 * are plain files in ./testdev/, and the drivers' ioctls are answered here
 * per node and scenario (RTGDEV_TEST).  make check; exit 0 when all pass.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#define RTGDEV_TEST
#define RTGDEV_DIR "testdev/"
#include <amix/rtgdev.h>

/* what each node's driver answers: 'C' GETCAPS with BOARD, 'O' an older
   zz9000 driver (GETCAPS EINVAL, PROBE + GETINFO with PRODUCT), 'X' ENXIO
   (no driver or no board) */
struct drv { const char *node; int kind; const char *board; int product; };
static struct drv drv[2];

static const struct drv *
drv_of(int fd)
{
    struct stat a, b;
    int i;

    if (fstat(fd, &a) < 0)
        return 0;
    for (i = 0; i < 2; i++)
        if (drv[i].node && stat(drv[i].node, &b) == 0 && a.st_ino == b.st_ino)
            return &drv[i];
    return 0;
}

int
rtgdev_test_ioctl(int fd, int cmd, void *arg)
{
    const struct drv *d = drv_of(fd);

    if (!d || d->kind == 'X') {
        errno = ENXIO;
        return -1;
    }
    if (cmd == RTGDEV_IOC_GETCAPS) {
        struct rtgdev_caps_ *c = arg;

        if (d->kind != 'C') {
            errno = EINVAL;
            return -1;
        }
        if (c->version != 1 || c->size != sizeof(*c)) {
            errno = EINVAL;
            return -1;
        }
        strcpy(c->board, d->board);
        c->depths = 1UL << 16;
        c->fb_size = 0x2e00000;
        return 0;
    }
    if (cmd == RTGDEV_IOC_PROBE)
        return 0;
    if (cmd == RTGDEV_IOC_GETINFO) {
        ((struct rtgdev_info_ *)arg)->product = d->product;
        return 0;
    }
    errno = EINVAL;
    return -1;
}

static int fails;

static void
check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "[OK]  " : "[FAIL]", what);
    if (!ok)
        fails++;
}

static void
setup(int z_kind, const char *z_board, int zz_kind, const char *zz_board, int zz_product)
{
    unlink("testdev/z3660rtg");
    unlink("testdev/zz9000");
    memset(drv, 0, sizeof(drv));
    if (z_kind) {
        close(open("testdev/z3660rtg", O_CREAT | O_RDWR, 0666));
        drv[0].node = "testdev/z3660rtg";
        drv[0].kind = z_kind;
        drv[0].board = z_board;
    }
    if (zz_kind) {
        close(open("testdev/zz9000", O_CREAT | O_RDWR, 0666));
        drv[1].node = "testdev/zz9000";
        drv[1].kind = zz_kind;
        drv[1].board = zz_board;
        drv[1].product = zz_product;
    }
}

int
main(void)
{
    struct rtgdev r, v[RTGDEV_MAX];
    int fd, n;

    mkdir("testdev", 0755);
    unsetenv("RTGDEV_DEV");

    /* a Z3660 kernel (rev 3): /dev/z3660rtg, no /dev/zz9000 */
    setup('C', "Z3660 RTG", 0, 0, 0);
    fd = rtgdev_open(RTGDEV_Z3660, O_RDWR, &r);
    check(fd >= 0 && r.type == RTGDEV_Z3660 && !strcmp(r.dev, "testdev/z3660rtg") &&
          !strcmp(r.card, "z3660") && !strcmp(r.board, "Z3660 RTG") && r.depths == 1UL << 16,
          "Z3660 on /dev/z3660rtg: found, card z3660, caps read");
    if (fd >= 0)
        close(fd);
    errno = 0;
    check(rtgdev_open(RTGDEV_ZZ9000, O_RDWR, &r) < 0 && errno == ENODEV, "no ZZ9000 there: ENODEV");
    check(rtgdev_list(v, RTGDEV_MAX) == 1 && v[0].type == RTGDEV_Z3660, "list: the Z3660 alone");

    /* the node is there but its driver has no board (FS-UAE, another card) */
    setup('X', 0, 0, 0, 0);
    errno = 0;
    check(rtgdev_open(RTGDEV_ANY, O_RDWR, &r) < 0 && errno == ENODEV, "node without board: none, ENODEV");
    check(rtgdev_list(v, RTGDEV_MAX) == 0, "list: empty");
    check(*rtgdev_node(RTGDEV_ANY) == 0, "rtgdev_node: \"\"");

    /* no nodes at all */
    setup(0, 0, 0, 0, 0);
    errno = 0;
    check(rtgdev_open(RTGDEV_Z3660, O_RDWR, &r) < 0 && errno == ENODEV, "no nodes: ENODEV");

    /* m6-msp: the zz9000 driver with the Z3660 rows, older than GETCAPS,
       on /dev/zz9000; /dev/z3660rtg is nodev there */
    setup('X', 0, 'O', 0, RTGDEV_PRODUCT_Z3660);
    fd = rtgdev_open(RTGDEV_Z3660, O_RDWR, &r);
    check(fd >= 0 && r.type == RTGDEV_Z3660 && !strcmp(r.dev, "testdev/zz9000") &&
          !strcmp(r.card, "z3660"), "older kernel: its Z3660 found on /dev/zz9000 by the driver's product");
    if (fd >= 0)
        close(fd);

    /* the gate kernel of rev 1: zz9000-z3660 with GETCAPS on /dev/zz9000 */
    setup(0, 0, 'C', "Z3660 RTG", 0);
    fd = rtgdev_open(RTGDEV_Z3660, O_RDWR, &r);
    check(fd >= 0 && r.type == RTGDEV_Z3660 && !strcmp(r.dev, "testdev/zz9000"),
          "rev 1 kernel: the Z3660 by its GETCAPS name on /dev/zz9000");
    if (fd >= 0)
        close(fd);

    /* an MNT ZZ9000 alone */
    setup(0, 0, 'C', "Zorro II board", 0);
    fd = rtgdev_open(RTGDEV_ANY, O_RDWR, &r);
    check(fd >= 0 && r.type == RTGDEV_ZZ9000 && !strcmp(r.card, "zz9000"), "ZZ9000 alone: card zz9000");
    if (fd >= 0)
        close(fd);
    errno = 0;
    check(rtgdev_open(RTGDEV_Z3660, O_RDWR, &r) < 0 && errno == ENODEV,
          "ZZ9000 alone: core 1 programs find no Z3660");

    /* both boards: console order Z3660 first, each on its node */
    setup('C', "Z3660 RTG", 'C', "Zorro II board", 0);
    n = rtgdev_list(v, RTGDEV_MAX);
    check(n == 2 && v[0].type == RTGDEV_Z3660 && v[1].type == RTGDEV_ZZ9000 &&
          !strcmp(v[1].dev, "testdev/zz9000"), "both: listed Z3660 then ZZ9000");
    fd = rtgdev_open(RTGDEV_ANY, O_RDWR, &r);
    check(fd >= 0 && r.type == RTGDEV_Z3660, "both: ANY is the Z3660 (console order)");
    if (fd >= 0)
        close(fd);
    fd = rtgdev_open(RTGDEV_ZZ9000, O_RDWR, &r);
    check(fd >= 0 && !strcmp(r.dev, "testdev/zz9000"), "both: the ZZ9000 on its own node");
    if (fd >= 0)
        close(fd);
    check(!strcmp(rtgdev_node(RTGDEV_ZZ9000), "testdev/zz9000"), "rtgdev_node(ZZ9000)");

    /* RTGDEV_DEV: that node only */
    setenv("RTGDEV_DEV", "testdev/zz9000", 1);
    check(rtgdev_list(v, RTGDEV_MAX) == 1 && v[0].type == RTGDEV_ZZ9000, "RTGDEV_DEV: only that node");
    errno = 0;
    check(rtgdev_open(RTGDEV_Z3660, O_RDWR, &r) < 0 && errno == ENODEV, "RTGDEV_DEV: no Z3660 elsewhere");
    unsetenv("RTGDEV_DEV");

    /* a node that exists but cannot be opened: its errno, not ENODEV */
    setup('C', "Z3660 RTG", 0, 0, 0);
    if (getuid() != 0) {
        chmod("testdev/z3660rtg", 0);
        errno = 0;
        check(rtgdev_open(RTGDEV_Z3660, O_RDWR, &r) < 0 && errno == EACCES, "no permission: EACCES");
        chmod("testdev/z3660rtg", 0666);
    }
    unlink("testdev/z3660rtg");
    rmdir("testdev");
    printf("%s: %d failure(s)\n", fails ? "FAILED" : "PASSED", fails);
    return fails != 0;
}
