/* nbpayload.h -- nb.h's addresses for the 68k side (C and assembler) */
#ifndef NBPAYLOAD_H
#define NBPAYLOAD_H
#define NB_IO_MARK      0x02000000
#define NB_IO_ARG       0x02000004
#define NB_RAM_BASE     0x04000000
#define NB_RAM_SIZE     0x01000000
#define NB_PARAM        (NB_RAM_BASE + NB_RAM_SIZE - 0x2000)
#define NB_TEXT         (NB_RAM_BASE + NB_RAM_SIZE - 0x8000)
#define NB_TEXT_LEN     0x4000
#define NB_STACK        (NB_RAM_BASE + NB_RAM_SIZE - 0x10000)
#define NB_TABLES       (NB_RAM_BASE + 0x00E00000)     /* the MMU's tables, 1 MB */
#define NB_MARK_S       0x4E425353
#define NB_MARK_E       0x4E425345
#define NB_MARK_D       0x4E425344
#define NB_MARK_X       0x4E425358
/* NB_PARAM longs */
#define NB_P_FLAGS      0
#define NB_P_CPU        1
#define NB_P_ITER       2
#define NB_P_SEED1      3
#define NB_F_MMU        1
#endif
