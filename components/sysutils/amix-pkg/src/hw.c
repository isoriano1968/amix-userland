/*
 * hw.c -- the boards this machine has, for org.amix.hw (amix-p5m's "hw"):
 *
 *   z3660         the Z3660's RTG (/dev/z3660rtg; on an older kernel its
 *                 zz9000 driver with the Z3660 rows, /dev/zz9000)
 *   z3660-core1   programs on the Z3660's ARM core 1 (c1load, c1q3, c1uae,
 *                 zzgl): every Z3660
 *   zz9000        the MNT ZZ9000 on /dev/zz9000
 *
 * The boards come from library/rtgdev (RTGIOC_GETCAPS, else the older zz9000
 * driver's PROBE and GETINFO; the type from the driver's answer): a node
 * without its driver or board is no board.  PKG_HW overrides it all (tests, and a
 * disk prepared for another machine): tags separated by commas or blanks,
 * "none" for none.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include "pkg.h"

/* the boards: amix-userland library/rtgdev (header only, built in from the
   tree: pkg bootstraps a stock AMIX and depends on nothing) */
#include <amix/rtgdev.h>

static char found[64];
static int probed;
const char *hw_why = "";		/* for amix-hw -v: what the probe saw */

static void
add(const char *tag)
{
	if (found[0])
		strcat(found, " ");
	strcat(found, tag);
}

static void
probe(void)
{
	const char *e = getenv("PKG_HW");
	static char why[128];
	struct rtgdev v[RTGDEV_MAX];
	int i, n;

	if (probed)
		return;
	probed = 1;
	if (e && *e) {
		char *t, *dup = xstrdup(e);

		for (t = strtok(dup, ", \t"); t; t = strtok(NULL, ", \t"))
			if (strcmp(t, "none") && strlen(found) + strlen(t) + 2 < sizeof(found))
				add(t);
		free(dup);
		hw_why = "PKG_HW";
		return;
	}
	n = rtgdev_list(v, RTGDEV_MAX);
	for (i = 0; i < n; i++) {
		if (v[i].type == RTGDEV_Z3660) {
			add("z3660");
			add("z3660-core1");
		} else
			add("zz9000");
		snprintf(why + strlen(why), sizeof(why) - strlen(why), "%s%s (%s)",
		    i ? ", " : "", v[i].dev, v[i].board);
	}
	hw_why = n ? why : "no RTG board (rtgdev: /dev/z3660rtg, /dev/zz9000)";
}

/* the tags, blank-separated ("" for none) */
const char *
hw_list(void)
{
	probe();
	return found;
}

/* does the machine have one of want's alternatives (tag|tag...)? */
int
hw_has(const char *want)
{
	char *dup, *t;
	int ok = 0;

	probe();
	dup = xstrdup(want);
	for (t = strtok(dup, "|"); t && !ok; t = strtok(NULL, "|")) {
		const char *p = found;
		size_t l = strlen(t);

		while ((p = strstr(p, t)) != NULL) {
			if ((p == found || p[-1] == ' ') && (p[l] == 0 || p[l] == ' ')) {
				ok = 1;
				break;
			}
			p += l;
		}
	}
	free(dup);
	return ok;
}
