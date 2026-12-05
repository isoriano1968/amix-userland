# c1next: a NeXT on the Z3660's ARM core 1

A NeXTcube or NeXTstation (68030 or 68040, NeXTSTEP 3.3 or OPENSTEP 4.2)
emulated on the Z3660's second Cortex-A9 core, bare metal, as its own core 1
program (`z3660ARM_Core_next.bin`), beside AMIX on the real 68060. The picture
goes into the RTG overlay, the sound to HDMI, the NeXT's disk is an image file
on the Z3660's SD card that core 0's firmware reads for core 1. AMIX starts it,
hands over the ROM and the configuration, and passes keyboard and mouse on.
It is uae4arm's design (`../uae4arm/DESIGN.md`) with Previous in uae's place.

```
 AMIX (68060)                                Z3660 core 1 (Cortex-A9, bare metal)
 ---------------------------------           ----------------------------------------
 c1next (setuid root)                         z3660ARM_Core_next.bin
   | /dev/zz9000: board memory                  core1_main.c  control page, MMU, faults,
   |   C1NX page 0x07AFD000 (commands,                        reload, input, stats
   |        input ring, log, stats)              c1platform.c  BMNeXT's platform layer
   |   window 0x07100000 (ROM, cfg in)           c1host.c      BMNeXT host.h: video, sound,
   |   overlay 0x06000000/0x06800000 <- picture                time, input on core 1
   |   HDMI 0x07CE0000 <------------- sound       src/port      BMNeXT's Previous host files
   |   C1BK 0x07AFC000 + 0x07400000 (AMIX:/)      Previous r1858 68040/68030 + MMU, SCSI, ...
   v                                             c1file.c      File_* -> C1BK block files,
 armbench -load (amix-gate firmware/core1)                     64 KB-piece cache (16 MB)
                                             Z3660 core 0 firmware
                                               core1_blk.c   C1BK server: "SD:/..." files
                                                             on FatFs 1: (then 0:), 16 KB a turn
```

## Choices

**Base: BMNeXT, not Previous on SDL.** BMNeXT (jhonnaker1/bmnext) runs Previous
SVN r1858 bare metal on a Raspberry Pi through Circle, with every host call
behind one header, `src/host.h`. core 1 implements that header (`c1host.c`)
and keeps BMNeXT's `src/port` files (main loop, screen, audio, keymap,
dialogs) as they are, so updates to BMNeXT and Previous come in by moving the
pinned commit. Circle itself, its USB/Wi-Fi/SD stack and BMNeXT's menu/OSD
are not used.

**Disk: an image on the SD card, read by core 0.** A NeXT disk is 400 MB to
2 GB; core 1's heap is about 200 MB. `SD:/next/os42.dd` in previous.cfg is a
file on the Z3660's SD card: core 1 posts requests in the C1BK page
(`files/core1/c1bk.h`: open, read, write, sync, size; big-endian words,
REQ/ACK counters, 2 MB buffer) and core 0's main loop serves them from FatFs
(`core1_blk.c` in the Z3660 firmware, branch claude/project-thread-b8szyq;
the loader advertises it with C1LD_FEAT_BLK = 8). `AMIX:/path` names go to
the same page with target 2 and c1next serves them from AMIX's file system
(slower; for a firmware without C1LD_FEAT_BLK). core 1 caches 64 KB pieces
(16 MB, LRU) and writes through.

**64-bit offsets.** The BSP's newlib has a 32-bit off_t; patch 0001 makes
Previous' File_Read/File_Write/File_Length and the SCSI sizes 64-bit so a 2 GB
image works.

**Video.** Previous draws 1120x832 (NeXTstation 2-bit or 12-bit colour) into
an RGB565 frame; c1host.c compares it to a shadow copy row by row, converts
changed rows to the overlay's 32-bit format, and flips the overlay buffer at
vblank (C1LD_W_FLIP). FPS limit C1NX_W_OVL_FPS (default 25).

**Sound** 44.1 kHz from the NeXT's sound DMA, written to the HDMI ring at
48 kHz.

**Input.** c1next (and later a Motif front end, as amixuae) sends USB HID
usages for keys, relative mouse moves and buttons through the C1NX input
ring; BMNeXT's keymap turns them into NeXT scan codes.

## Speed

nextbench measured Previous' CPU on core 1: 68040+MMU at 32% of a 25 MHz
NeXTstation, 68030+MMU at 83%. OPENSTEP 4.2 needs a 68040, so it runs at
about a third of real speed; NeXTSTEP 3.3 on a 68030 cube is close to real
time.

## Results

| where | what | result |
|---|---|---|
| qemu-system-arm Zynq on oi-x7 (2026-12-04) | real core 1 ELF, NeXTstation Color 32 MB, v66 ROM, OPENSTEP 4.2 2gb.dd as `SD:/next/os42.dd` through C1BK (fakenext.py as core 0) | boots to the OPENSTEP login window in under 10 min; 11-15% under TCG (qemu's speed, not the board's) |
| A3000 + Z3660, core 1 at 866 MHz (2026-12-04) | c1next from /tmp, NeXTstation Color 32 MB, v66 ROM, no disk | ROM self-test and boot sequence run; 24-25% of a 25 MHz NeXTstation, about 22 frames a second, 2 sound gaps in 90 s |

On the board OPENSTEP waits for its disk: the box's own disk is too small
for the 2 GB image (AMIX:/), and the SD path needs the Z3660 firmware with
core1_blk.c on the card.

First board run: c1next wrote one `[System]` block per key, Previous'
cfgopts.c reads only the first block, so the NeXT came up as a 68030 with
the 68040 ROM and halted. c1next now puts every key into its section's
first block.

## Front end

desktop/cde-amixnext (`cde-apps/amixnext`): machine, memory, ROM, SCSI disks
0 and 1 and a CD-ROM (`SD:` names are on the SD card), Start, Stop, Reset,
Power key; a window under the overlay takes keys (X keysyms to USB HID
usages) and the mouse, as amixuae does for c1uae.

## Testing on the PC

`files/qemu/run.sh` runs the real core 1 ELF in qemu-system-arm's
xilinx-zynq-a9 with its DDR a shared file; `fakenext.py` plays core 0 and
AMIX (loader, C1BK server, overlay flips, keys, PPM screenshots).

    make check ROM=<NeXT ROM> DISK=<disk image> [SECS=600]

## Use on AMIX

    c1next -rom /usr/share/next/Rev_2.5_v66.BIN -machine station -color \
           -mem 32 -sd 0 next/os42.dd

loads the core, uploads the ROM and previous.cfg, starts it and reads
commands on stdin (key, mouse, buttons, place, hide, show, pause, reset,
restart, power, volume, stop). See the comment at the top of
`files/amix/c1next.c`.

ROMs and NeXT software are not in this component.

## Board state, 2026-12-05 (OPENSTEP disk on a Z3660 SCSI unit)

- os42.hdf (the OPENSTEP 4.2 m68k disk, 2gb.dd less its last 512-byte block: the
  firmware's upload takes Content-Length through atoi, so 2^31 bytes do not fit; the
  NeXT partition ends 64 KB before the end) is on the card at 1:/hdf/os42.hdf, read
  back with the same sha256. z3660cfg.txt has `hdf7 hdf/os42.hdf`, preset3.txt
  (the A3000's active preset: its scsiN lines win) has `scsi4 7`. files/tools/z3up.sh
  did it from the P52 (waits for the web server, boot menu C then P; backs up the live
  config first); z3restore.sh puts the backups back.
- AMIX names Z3660 unit n c<8+n in hex>d0: unit 2 is cad0 (AMIX's swap disk), unit 4
  ccd0. AMIX shows the NeXT label (dlV3, PreviousHDD-512) at ccd0s0 block 0.
- c1next runs armbench through system(); /bin/sh drops a set-user-id root back to the
  caller, so a user's start failed ("armbench ... failed") whenever core 1 ran another
  core (after a cold boot). c1next now becomes root through and through until its drop.
- Open: started from ID 4 the NeXT stayed in the ROM (no disk boot); the A3000 dropped
  off the network around a raw read of ccd0 near its end. Not yet explained: needs
  amixnext.log from a run with `SCSI disk 0 from: Z3660 SCSI ID 4`.
