/* dirent.h for the ARM builds (newlib has none; Previous's sysdeps.h asks for
 it): the CPU core opens no directories */
#ifndef NB_DIRENT_H
#define NB_DIRENT_H
#include <sys/types.h>
typedef struct nb_dir DIR;
struct dirent { ino_t d_ino; char d_name[256]; };
#endif
