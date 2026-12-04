/*
 * rtgls -- the RTG boards this Amiga has (amix-userland library/rtgdev):
 * one line each, in console order: node, X card, board, depths.
 *
 *   rtgls            every board
 *   rtgls -t TYPE    exit 0 if a board of TYPE (z3660, zz9000) is there
 *   rtgls -n TYPE    print its node (rc scripts: DEV=`rtgls -n z3660`)
 *   rtgls -c         print the first board's X card (the console card)
 */
#include <stdio.h>
#include <string.h>
#include <amix/rtgdev.h>

static int
type_of(const char *s)
{
    if (!strcmp(s, "z3660"))
        return RTGDEV_Z3660;
    if (!strcmp(s, "zz9000"))
        return RTGDEV_ZZ9000;
    if (!strcmp(s, "any"))
        return RTGDEV_ANY;
    return -1;
}

int
main(int argc, char **argv)
{
    struct rtgdev v[RTGDEV_MAX];
    int n, i, t;

    if (argc == 3 && (!strcmp(argv[1], "-t") || !strcmp(argv[1], "-n"))) {
        const char *node;

        if ((t = type_of(argv[2])) < 0) {
            fprintf(stderr, "rtgls: %s: z3660, zz9000 or any\n", argv[2]);
            return 2;
        }
        node = rtgdev_node(t);
        if (!*node)
            return 1;
        if (argv[1][1] == 'n')
            printf("%s\n", node);
        return 0;
    }
    n = rtgdev_list(v, RTGDEV_MAX);
    if (argc == 2 && !strcmp(argv[1], "-c")) {
        if (n == 0)
            return 1;
        printf("%s\n", v[0].card);
        return 0;
    }
    if (argc != 1) {
        fprintf(stderr, "usage: rtgls [-c | -t TYPE | -n TYPE]\n");
        return 2;
    }
    for (i = 0; i < n; i++) {
        printf("%-14s %-7s %-12s", v[i].dev, v[i].card, v[i].board);
        if (v[i].depths) {
            printf(" depths");
            for (t = 8; t <= 24; t++)
                if (v[i].depths & (1UL << t))
                    printf(" %d", t);
        }
        printf("\n");
    }
    return n ? 0 : 1;
}
