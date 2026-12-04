/*
 * c1_prefix.h -- included first into every file built for core 1 (before
 * BMNeXT's previous_prefix.h).  The Xilinx BSP's newlib is the Arm GNU
 * Toolchain's: a few POSIX bits Circle's newlib has and it lacks.
 */
#ifndef C1_PREFIX_H
#define C1_PREFIX_H
#include <sys/types.h>
#include <sys/stat.h>
#include <time.h>
/* PATH_MAX from newlib itself (Debian's toolchain's limits.h stops at GCC's) */
#include <sys/syslimits.h>
#ifdef __cplusplus
extern "C" {
#endif
int usleep(useconds_t);
unsigned sleep(unsigned);
int lstat(const char *, struct stat *);
#ifdef __cplusplus
}
#endif
#endif
