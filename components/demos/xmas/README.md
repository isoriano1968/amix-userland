# AMIX Christmas demo

A Christmas demo for AMIX on the Amiga 3000 with a Z3660: every pixel is
computed on the board's ARM core 1, as in the Halloween intro. The picture is
the amix core's effect `ZFX_XMAS` (amix-gate `firmware/core1/zzgl/xmasfx.c`,
amix core 1.6, package `system/z3660-core-amix`): a small rasterizer of its
own (triangles, bilinear textures, alpha and additive blending, NEON for the
blends) instead of a GL stream through Mesa. The 68060 opens the window, hands
core 1 the logos once (`zzgl_effect_image`), then sends one command a frame,
the time and the music's level (`zzgl_effect_run`), and mixes the music.
`xmas.sh` starts it from `/opt/xmas` and loads the amix image first when core
1 runs another program or an amix older than 1.6; the CDE control is in the
AMIX subpanel (only with the board).

Version 1 drew the same scenes with GL calls on the 060, marshalled to core 1
by libzzgl: about 8 fps at 640x480.

- night sky with twinkling stars, a moon, three layers of snow (parallax),
  snowy hills with pines and houses scrolling by at two speeds
- the AMIX logo as a waving 3D banner over turning copper bars, "MERRY
  CHRISTMAS" bouncing above it
- a turning 3D Christmas tree: snow on the branch tips, baubles, a chain of
  chasing lights, a star, presents
- a plasma tribute to Sun Microsystems and Commodore-Amiga
- a sine scroller with the greetings (AMIX, Amiga, Sun Microsystems,
  OpenIndiana, the A3000, the Z3660)
- with the music: the copper bars swell and brighten, the tree's lights and
  star glow with how loud the voices just heard are

Esc, q, a mouse click or closing the window quits; so do SIGTERM, SIGINT
and SIGHUP. Every way out stops the music, silences the HDMI and closes core
1's session (if the frame loop hangs on core 1, an alarm does it after two
seconds).

## What is ours

Everything in the package: the font and the shapes are made by `xmasfx.c`, the
AMIX logo comes from `doc/assets/amix-logo.png`, the icons are drawn by
`mkassets.py`, and the music is written by `mkmod.py` at build time: a
4-channel module with our arrangement of Jingle Bells (J. L. Pierpont, 1857)
and Deck the Halls (traditional), every instrument synthesised. libmikmod
plays it on the board's HDMI, else on Paula, else on `/dev/audio`.

## The optional tribute logo

`xmas` shows `logos/sun.tga` (beside the program) when it exists, else the
tribute is set in our own letters. That picture is a third party's mark: it is
not in git and not in the package. Make it locally with
`make extra-logo SRC=picture OUT=file.tga` (at most 256 pixels, 32-bit TGA)
and copy it to `/opt/xmas/logos/sun.tga` on the box yourself.

## Tests on the PC

`make host-shots` builds `xmas.c` with `xmas_host.c` and amix-gate's
`xmasfx.c`, the code core 1 runs, and writes `build/host/xmas-<n>.png` for the
seconds in `SHOTS` at the music level `LEVEL` (0 to 1, default 0), reduced to
5-6-5 as the Z3660's HDMI shows them; `EXTRA_LOGO=file.tga` adds the tribute
logo. The PC computes the blends without NEON with the same arithmetic: its
frames equal core 1's to the bit (checked under qemu, amix-gate
`tests/qemu/effect.py`), and the version 1 GL pictures to within rounding at
the edges.

`XMAS_SECONDS=n` stops after n seconds and prints the frame rate,
`XMAS_START=n` starts at second n, `XMAS_W`/`XMAS_H` set the window (640x480;
the layout scales, the fill cost grows with it).
