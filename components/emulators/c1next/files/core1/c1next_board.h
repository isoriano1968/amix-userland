/*
 * c1next_board.h -- z3660ARM_Core_next: what core 1 and AMIX (c1next, the
 * front end's helper) share in the Z3660's board memory.  The same layout
 * as uae4arm's c1uae_board.h (the image runs alone on core 1 and takes the
 * player's areas), with the NeXT's needs: a bigger picture, USB HID key
 * codes (BMNeXT's keymap.c maps them to the NeXT's keyboard) and disks
 * that do not fit in memory (c1bk.h).
 *
 * Offsets are from the start of board memory: the ARM sees them at
 * 0x18000000 + offset, the 68k through /dev/z3660rtg (mmap offset = board
 * offset - 2 MB).  Words are big-endian (the 68k's order); the ARM swaps.
 *
 * Start-up (c1next):
 *   1. armbench -load/-reload z3660ARM_Core_next.bin, wait for HB_MAGIC_READY
 *      and C1NX_MAGIC
 *   2. the 68k names the files (C1NX_W_FILES, names at C1NX_NAMES_OFF): the
 *      ROM and previous.cfg, small images if any; per file up to
 *      C1NX_WIN_SIZE at a time into the window, C1NX_W_CHUNK_* and CMD_CHUNK
 *   3. the config text (C1NX_TEXT_OFF), then CMD_START: core 1 starts
 *      Previous with /previous.cfg, state C1NX_RUNNING
 *   4. while it runs: input events into the ring, the picture and sound go
 *      out by themselves, disk images on the SD card are read and written
 *      through core 0 (c1bk.h, "SD:/..."), or through c1next ("AMIX:/...")
 *   5. CMD_STOP: core 1 leaves the NeXT, state C1NX_STOPPED; -reload works
 *
 * Polling: the 68k reads this page at <= 10 Hz (its reads of board memory
 * stall core 0's main loop); writes are cheap.
 */
#ifndef C1NEXT_BOARD_H
#define C1NEXT_BOARD_H

#define C1NX_OFF            0x07AFD000UL    /* the control page (ZZAV_OFF: no player in this image) */
#define C1NX_MAGIC          0x43314E58UL    /* "C1NX": the core runs and listens */
#define C1NX_VERSION        0x00000100UL    /* 0.1.0 of this protocol */

/* files in: the first half of the player's packet ring (ZZAV_RING_OFF,
   uncached on both cores); c1bk.h's data buffer is the second half */
#define C1NX_WIN_OFF        0x07100000UL
#define C1NX_WIN_SIZE       0x00300000UL
/* the overlay's two buffers (the player's ZZAV_OVL_OFF, OFF1): 8 MB each,
   1120x832 at 4 bytes a pixel is 3.6 MB */
#define C1NX_OVL0_OFF       0x06000000UL
#define C1NX_OVL1_OFF       0x06800000UL
/* the board's HDMI sound ring, 48 kHz 16-bit stereo, little-endian, played
   by the audio formatter's DMA (started by the 68k: REG_ZZ_AUDIO_PARAM 0,
   VAL 0x07CE0000, as vplay and c1uae) */
#define C1NX_HDMI_OFF       0x07CE0000UL
#define C1NX_HDMI_SIZE      30720UL
#define C1NX_HDMI_POS_REG   0x7FC00128UL    /* the DMA's byte position in it (ARM address) */

/* C1NX_W_STATE */
enum { C1NX_IDLE, C1NX_LOADING, C1NX_RUNNING, C1NX_STOPPED, C1NX_FAILED };

/* C1NX_W_CMD, from the 68k; core 1 sets it back to 0 when done (result in C1NX_W_RESULT) */
enum {
    C1NX_CMD_NONE,
    C1NX_CMD_CHUNK,         /* C1NX_W_CHUNK_FILE/_OFF/_LEN bytes from the window */
    C1NX_CMD_START,         /* start Previous: config text, /previous.cfg */
    C1NX_CMD_STOP,
    C1NX_CMD_FLUSH,         /* next changed block of a writable in-memory file into the window */
    C1NX_CMD_RESET,         /* C1NX_W_ARG 0: the NeXT's reset button (warm), 1: off and on (cold) */
    C1NX_CMD_PAUSE,         /* C1NX_W_ARG 1 pause, 0 go on */
    C1NX_CMD_POWER          /* the NeXT's power key (its keyboard's): pressed, then released */
};

/* files held in core 1's memory: the ROM, previous.cfg, small images.
   The names are what previous.cfg says (the core needs no file system). */
#define C1NX_MAX_FILES      8
#define C1NX_NAME_LEN       120
#define C1NX_FILE_RW        1               /* flag: changes come back (CMD_FLUSH) */

/* the 32-bit words of the page */
enum {
    C1NX_W_MAGIC, C1NX_W_VERSION, C1NX_W_STATE, C1NX_W_CMD, C1NX_W_ARG, C1NX_W_RESULT,
    C1NX_W_FRAMES,              /* core 1: pictures shown since START */
    C1NX_W_SPEED,               /* core 1: percent of the real NeXT's speed (Previous's own count) */
    C1NX_W_EMU_MHZ,             /* core 1: the emulated CPU's MHz, x100 */
    C1NX_W_SKIPPED,             /* core 1: pictures not shown */
    C1NX_W_UNDERRUNS,           /* core 1: sound ran dry */
    C1NX_W_CPU_HZ,              /* core 1: the ARM clock it measured with */
    C1NX_W_DISK_READS,          /* core 1: c1bk reads (cache misses), */
    C1NX_W_DISK_WRITES,         /*         writes, */
    C1NX_W_DISK_HITS,           /*         and reads from the cache */
    C1NX_W_PC,                  /* the 68k's PC in the NeXT (debugging) */
    C1NX_W_CHUNK_FILE, C1NX_W_CHUNK_OFF, C1NX_W_CHUNK_LEN,
    C1NX_W_DIRTY,               /* core 1: changed blocks of in-memory files waiting */
    C1NX_W_FLUSH_FILE, C1NX_W_FLUSH_OFF, C1NX_W_FLUSH_LEN,  /* core 1: what CMD_FLUSH put in the window */
    C1NX_W_OVL_PITCH, C1NX_W_OVL_ROW0, C1NX_W_OVL_MAXW, C1NX_W_OVL_MAXH,  /* 68k: where the picture goes */
    C1NX_W_OVL_FPS,             /* 68k: pictures a second at most (0: 25) */
    C1NX_W_VOLUME,              /* 68k: 0-256 */
    C1NX_W_IN_HEAD,             /* 68k: next input event it writes */
    C1NX_W_IN_TAIL,             /* core 1: next input event it reads */
    C1NX_W_LOG_HEAD,            /* core 1: bytes written into the log ring */
    C1NX_W_ERR,                 /* core 1: why C1NX_FAILED (C1NX_E_*) */
    C1NX_W_OWNER,               /* 68k: the pid of the c1next that runs the NeXT (0: none) */
    C1NX_W_NEXT_STATE,          /* core 1: 0 running, 1 switched off, 2 CPU halted, 3 Previous stopped */
    C1NX_W_FRAME_US,            /* core 1: what the last picture took to convert, us */
    C1NX_W_SAMPLE = 40,         /* core 1, 4 times a second (private timer): count, then the
                                   interrupted pc, lr, sp, then code addresses on its stack */
    C1NX_W_SAMPLE_END = 60,
    C1NX_W_FILES = 64,          /* C1NX_MAX_FILES x { size, flags, crc32 }, names at C1NX_NAMES_OFF */
    C1NX_W_NWORDS = C1NX_W_FILES + C1NX_MAX_FILES * 3
};

enum { C1NX_E_NONE, C1NX_E_NOMEM, C1NX_E_FILE, C1NX_E_CONFIG, C1NX_E_CORE, C1NX_E_PREVIOUS };

/* byte offsets inside the page */
#define C1NX_NAMES_OFF      0x200           /* C1NX_MAX_FILES x C1NX_NAME_LEN */
#define C1NX_IN_OFF         0x600           /* input ring: C1NX_IN_N events of 4 bytes */
#define C1NX_IN_N           256
#define C1NX_TEXT_OFF       0xA00           /* config text: "key=value\n" lines, NUL-ended */
#define C1NX_TEXT_LEN       0x300
#define C1NX_LOG_OFF        0xD00           /* core 1's messages, a ring of C1NX_LOG_LEN bytes */
#define C1NX_LOG_LEN        0x300

/*
 * Input events: one 32-bit word, type << 24 | data
 *   KEY     down << 16 | USB HID usage (keyboard page; c1next maps X keysyms)
 *   MOUSE   dx (signed 12 bits) << 12 | dy (signed 12 bits)
 *   BUTTONS mouse buttons (bit 0 left, 1 right, 2 middle)
 */
enum { C1NX_EV_KEY = 1, C1NX_EV_MOUSE, C1NX_EV_BUTTONS };

/* the config text's lines: "opt=<name>=<value>" BMNeXT's settings (volume,
   fps, audio_buffer_ms, ...), "cfg=<file name>" the previous.cfg to start
   with (default /previous.cfg) */

#endif
