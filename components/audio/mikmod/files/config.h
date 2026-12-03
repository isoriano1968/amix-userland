/* config.h for mikmod 3.2.9 on AMIX (m68k SVR4), cross-built with gcc 14:
   what configure would find, written by hand because configure knows no
   AMIX host.  Checked against the sysroot: AMIX's headers and libc, ncurses
   6.6 (library/ncurses) and libamixc99.so.1 (library/amixc99), which every
   program linked through pkg-config gets. */

/* headers */
#define HAVE_CURSES_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_MEMORY_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_IOCTL_H 1
#define HAVE_SYS_PARAM_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_WAIT_H 1
#define HAVE_TERMIOS_H 1
#define HAVE_UNISTD_H 1
#define STDC_HEADERS 1
/* not on AMIX: strings.h, fnmatch.h, sched.h; ncurses's curses.h is enough */

/* TIOCGWINSZ is in <sys/termios.h>, which <termios.h> brings in, not in
   <sys/ioctl.h>: undefined, mwindow.c includes <termios.h> */
#undef GWINSZ_IN_SYS_IOCTL

/* libamixc99.so.1: snprintf, vsnprintf, usleep (declared in AMIX's headers
   as gcc 14 sees them) and strcasecmp */
#define HAVE_SNPRINTF 1
#define HAVE_VSNPRINTF 1
#define HAVE_USLEEP 1
#define HAVE_USLEEP_PROTO 1

/* not in AMIX's libc: fnmatch, getopt_long_only, mkstemp, srandom/random.
   The build compiles upstream's mfnmatch.c and getopt_long.c; mutilities.c
   has its own mkstemp; mlist.c takes rand/srand without HAVE_SRANDOM */

/* ncurses 6.6 */
#define HAVE_NCURSES_RESIZETERM 1

/* no threads: mplayer.c updates from the main loop */

/* O_BINARY: DOS's text/binary open mode, used without a guard */
#ifndef O_BINARY
#define O_BINARY 0
#endif

/* AMIX's <sys/stat.h> has S_IFLNK and S_IFSOCK but not their S_IS macros */
#ifndef S_ISLNK
#define S_ISLNK(mode) (((mode) & 0xF000) == S_IFLNK)
#endif
#ifndef S_ISSOCK
#define S_ISSOCK(mode) (((mode) & 0xF000) == S_IFSOCK)
#endif

/* the system-wide mikmodrc */
#define PACKAGE_DATA_DIR "/usr/local/share/mikmod"

#define PACKAGE "mikmod"
#define PACKAGE_NAME "mikmod"
#define PACKAGE_TARNAME "mikmod"
#define PACKAGE_VERSION "3.2.9"
#define PACKAGE_STRING "mikmod 3.2.9"
#define PACKAGE_BUGREPORT ""
#define PACKAGE_URL ""
#define VERSION "3.2.9"
