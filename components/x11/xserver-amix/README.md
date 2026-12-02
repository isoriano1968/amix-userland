# x11/xserver-amix: Xamix, the AMIX X server

`Xamix` is the X11R6.3 X server for AMIX (DDX `programs/Xserver/hw/amix`).
It is one server for every graphics card; the cards are drivers inside it,
named after the card:

| driver | cards | kernel device | depths |
|---|---|---|---|
| `z3660` | Z3660 RTG | `/dev/z3660rtg` (major 55, amix-gate io/z3660rtg); else `/dev/zz9000` (major 49) if the board there is a Z3660 (the z3660 kernel variant's built-in RTG) | 16 |
| `zz9000` | MNT ZZ9000 (a Z3660 is refused: use `z3660`) | `/dev/zz9000` (major 49) | 16, 24 (32-bit pixels) |
| `cirrus` | Village Tronic Picasso II/II+ (GD542x) | `/dev/rtgfb` (major 54) | 8 |
| `va2000` | later | | |

`-card NAME` or `/etc/X11/amix-card` picks the driver, else the server probes
them in this order (docs/MODULAR-X-SERVER-EVALUATION.md); a card file whose
card finds no board falls back to the probe.  `-device PATH` replaces the
node of the card `-card` (or the card file) names.  The name follows the X
convention of one server per platform (Xsun, Xhp).

**Depths.**  `-depth N` (or `-rtgdepth N`; 8, 15, 16, 24, or 32 for 24 in
32-bit pixels), else the card file's second word, else 16.  The z3660 and
zz9000 cards ask the kernel driver (`RTGIOC_GETCAPS`, amix-gate
io/rtgcaps.h, copied byte for byte into rtg/rtgcaps.h) which depths the board
shows and offer those they draw: the Z3660's HDMI is RGB565, its modes are 8,
15 and 16 bit, and X gets 16 (8 waits for a colour table op, 15 for a 15-bit
layer); `-depth 24` or `32` there stops the server with the board's depths.
A kernel without the ioctl (EINVAL, ENOTTY) gets the old static facts: Z3660
16, ZZ9000 16 and 24.  RandR takes its sizes from the kernel's mode list
(`RTGCAP_MODE_LIST`) and offers rates only with `RTGCAP_REFRESH`.

**Old name.** Until 2026-11-16 the server was `Xzz9000` and this component
was `x11/xzz9000`.  The evaluations in `docs/`, the benchmarks in `bench/`
and measurement notes elsewhere keep `Xzz9000` where they describe what was
measured or built then.  The AMIX material the build reads and writes stays
in `private/xzz9000/` (`src`, `disk`, `log`, `sysroot-mirror` are links to
it).

## Build

    sh build.sh          (or: make build)
    make stage           the package's files in build/stage (Xamix stripped)

The tree is x11/x11r6.3's: its `install.sh` unpacks the pristine xc-1/2/3
archives and applies `0001-amix-port.patch`, then build.sh applies
`local-*.patch` in the order it gives.  The port patch already holds the RTG
fork's X patches (amix-z3660rtg 1.0, `91667de`, the same archive as
x11/x11r6.3's `RTG_COMMIT`) and the first local changes (CopyWindow box
order, PaintWindow tiles, pattern fills, bell, PutImage by move16,
ZZ9K-SOFT3D, the per-GC traces under `ZZ9000_DEBUG`); they were applied here
on top of an older hand-made port tree until 2026-12-02 and are in git
history.  The local patches on top: xtrans-unix-fifo, randr (with RandR's DIX
and headers pristine from xorg-server 1.0.2 and randrproto 1.1.2, fetched by
the Makefile, SOURCES.sha256), randr-rates, rtg-cardops (rebased onto the
port patch, whose amixIo.c and zz9000draw.c had `-move16` off by default;
the core's rtgcpu.c chooses move16 by CPU instead), rtg-cirrus, rtg-z3660.
The fork's `x11/cross/host.def` is in `files/` (its sum in
`patches/amix-z3660rtg.sha256`, checked by build.sh) and
`x11/cross/imakecpp.sh` is `imakecpp.sh`.  No outside checkout is read.

MIT-SHM: the port patch's amix.cf takes `HasShm` from `AmixHasShm` (NO for
the stock kernel); the generated host.def turns it on (`#undef`/`#define
HasShm YES`) for the port kernel.  /usr/amiga and /usr/ucblib come from the
AMIX sysroot (developer/amix/sysroot), the HDF only for a sysroot without
them.  Output: `src/xc/programs/Xserver/Xamix`.

## On the machine

| file | what |
|---|---|
| `/usr/x11r6/bin/Xamix` | the server |
| `/usr/x11r6/bin/X` | link to `Xamix` |
| `/usr/x11r6/man/man1/Xserver.1` | the DIX options (hw/amix's `Xamix.man` is still Xsun's page and is not installed) |
| `/usr/dt/bin/Xamix-dt` | the server as dtlogin and startcde start it: limits, library path, `-mode` from `$RTG_MODE` or `/etc/dt/config/rtg-mode` (1920x1080 by default on the Z3660 only), fonts; log `/var/dt/Xamix.log` (the package desktop/cde-dtlogin) |
| `/etc/dt/config/Xservers` | `:0 Local local_uid@console root /usr/dt/bin/Xamix-dt :0` |

Stock AMIX's X11R5 server stays in `/usr/X/bin` and does not collide.

## Switching an existing system from Xzz9000

A system installed before 2026-11-16 has `/opt/amix/bin/Xzz9000` and
`/opt/amix/bin/Xzz9000-dt`, and its `Xservers` names `Xzz9000-dt`.  They
keep working until the new package is installed; the update does, in order:

1. install `Xamix` as `/usr/x11r6/bin/Xamix.new`, check its sha256, `mv` it
   into place, then the `X` link;
2. install `Xamix-dt` the same way, then rewrite `/etc/dt/config/Xservers`
   to name it (the package desktop/cde-dtlogin does steps 2-3 and refuses
   to run without `/usr/x11r6/bin/Xamix`);
3. remove `/opt/amix/bin/Xzz9000-dt` and `/opt/amix/bin/Xzz9000`.  No
   backup copies: to go back, rebuild the old version from git.

The running server keeps running; the new one starts with the next X start
(`/etc/init.d/dtlogin stop` and `start`, or a reboot).  Tools that
look for the old names must change too: amixdisplay's docs, the AMIX
Installer.
