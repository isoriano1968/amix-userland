# AMIX Christmas demo

A Christmas demo for AMIX on the Amiga 3000 with a Z3660: the 68060 moves
everything and mixes the music, the GL on the board's ARM core 1
(`libzzgl.so.1`) draws it. `xmas.sh` starts it from `/opt/xmas`; the CDE
control is in the AMIX subpanel (only with the board).

- night sky with twinkling stars, a moon, three layers of snow (parallax),
  snowy hills with pines and houses scrolling by at two speeds
- the AMIX logo as a waving 3D banner over turning copper bars, "MERRY
  CHRISTMAS" bouncing above it
- a turning 3D Christmas tree: snow on the branch tips, baubles, a chain of
  chasing lights, a star, presents
- a plasma tribute to Sun Microsystems and Commodore-Amiga
- a sine scroller with the greetings (AMIX, Amiga, Sun Microsystems,
  OpenIndiana, the A3000, the Z3660)

Esc, q, a mouse click or closing the window quits; so do SIGTERM, SIGINT
and SIGHUP. Every way out stops the music, silences the HDMI and closes core
1's session (if the frame loop hangs on core 1, an alarm does it after two
seconds).

## What is ours

Everything in the package: the font and the shapes are made by `xmas.c`, the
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

`make host-shots` builds `xmas.c` with `xmas_host.c` against the PC's Mesa
(EGL, llvmpipe) and writes `build/host/xmas-<n>.png` for the seconds in
`SHOTS`, reduced to 5-6-5 as the Z3660's HDMI shows them;
`EXTRA_LOGO=file.tga` adds the tribute logo. xmas.c uses only the GL calls
zzgl marshals.

`XMAS_SECONDS=n` stops after n seconds and prints the frame rate,
`XMAS_START=n` starts at second n, `XMAS_W`/`XMAS_H` set the window (640x480;
the layout scales, the fill cost grows with it).
