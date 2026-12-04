/*
 * c1bk.h -- core 1's block files: a disk image too big for core 1's memory
 * (OPENSTEP 4.2's is 2 GB), read and written a piece at a time by a server
 * that has the file.  Two servers, one protocol:
 *
 *   core 0 (the Z3660 firmware), for files on the board's SD card: core 1
 *     names them "SD:/path" (FatFs: the data volume 1:, else the boot
 *     volume 0:).  The firmware says it serves them with C1LD_FEAT_BLK in
 *     the loader block's C1LD_W_FEAT.  Its main loop polls C1BK_W_REQ every
 *     turn (one uncached word) and does at most one request a turn.
 *   c1next on AMIX, for files AMIX has ("AMIX:/path"): slower (the 68k
 *     polls board memory, and each of its reads stalls core 0), a fallback
 *     for a firmware without C1LD_FEAT_BLK and for files on AMIX's disks.
 *
 * One request at a time: core 1 (the client) fills the words and, for a
 * write, the data at C1BK_BUF_OFF; then C1BK_W_REQ += 1.  The server that
 * C1BK_W_TARGET names does it and sets C1BK_W_ACK = C1BK_W_REQ, the result
 * in C1BK_W_STATUS (0, or a negative C1BK_E_*) and C1BK_W_RES_*.
 *
 * The page and the buffer are in board memory, uncached on both ARM cores
 * (the MPEG FIFO's megabyte and the player's packet ring), words big-endian
 * as everything the 68k may read.  This file is the same in amix-userland's
 * emulators/c1next and in the Z3660 firmware (core1_blk.h).
 */
#ifndef C1BK_H
#define C1BK_H

#define C1BK_OFF            0x07AFC000UL    /* board offset of the page */
#define C1BK_MAGIC          0x4331424BUL    /* "C1BK": core 1's client is there */
#define C1BK_BUF_OFF        0x07400000UL    /* the data */
#define C1BK_BUF_SIZE       0x00200000UL    /* at most this much a request */
#define C1LD_FEAT_BLK       8               /* in C1LD_W_FEAT: core 0 serves "SD:/" */

enum { C1BK_TARGET_CORE0 = 1, C1BK_TARGET_AMIX = 2 };

enum {
    C1BK_OP_NONE,
    C1BK_OP_OPEN,       /* name at C1BK_NAME_OFF, ARG 1 = for writing too:
                           RES_HANDLE, RES_SIZE_HI/LO */
    C1BK_OP_CLOSE,      /* HANDLE */
    C1BK_OP_READ,       /* HANDLE, OFF_HI/LO, LEN -> the buffer, RES_LEN */
    C1BK_OP_WRITE,      /* HANDLE, OFF_HI/LO, LEN <- the buffer, RES_LEN */
    C1BK_OP_SYNC,       /* HANDLE: to the card */
    C1BK_OP_SIZE        /* name, no open: RES_SIZE_HI/LO */
};

enum {
    C1BK_E_OK = 0,
    C1BK_E_NOENT = -2,  /* no such file */
    C1BK_E_IO = -5,     /* the card (FatFs) failed */
    C1BK_E_BADF = -9,   /* no such handle */
    C1BK_E_NOMEM = -12, /* no free handle */
    C1BK_E_ROFS = -30,  /* opened for reading only */
    C1BK_E_INVAL = -22  /* the request makes no sense */
};

enum {
    C1BK_W_MAGIC,       /* core 1, when its client starts */
    C1BK_W_REQ,         /* core 1: a new request when it changes */
    C1BK_W_ACK,         /* the server: the request done */
    C1BK_W_TARGET,      /* core 1: C1BK_TARGET_* */
    C1BK_W_OP,
    C1BK_W_ARG,
    C1BK_W_HANDLE,
    C1BK_W_OFF_HI, C1BK_W_OFF_LO,
    C1BK_W_LEN,
    C1BK_W_STATUS,      /* the server */
    C1BK_W_RES_HANDLE,
    C1BK_W_RES_SIZE_HI, C1BK_W_RES_SIZE_LO,
    C1BK_W_RES_LEN,
    C1BK_W_SERVED,      /* the server: requests done, for ztop */
    C1BK_W_NWORDS
};

#define C1BK_NAME_OFF       0x100           /* the name, NUL-ended */
#define C1BK_NAME_LEN       256
#define C1BK_MAX_HANDLES    4               /* open files a server keeps */

#endif
