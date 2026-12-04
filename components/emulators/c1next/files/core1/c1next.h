/* c1next.h -- what the parts of z3660ARM_Core_next share */
#ifndef C1NEXT_H
#define C1NEXT_H
#include <stddef.h>
#include <stdint.h>

/* core1_main.c: the harness */
extern volatile uint8_t *const c1p_board;       /* board memory, as core 1 sees it */
uint32_t c1p_uget(int w);                       /* a word of the C1NX page */
void c1p_uput(int w, uint32_t v);
uint64_t c1p_now_us(void);
uint32_t c1p_cpu_hz(void);
void c1p_log(const char *s);
void c1p_idle_us(unsigned us);                  /* waits, counted as idle for ztop */
/* the 68k's commands and input while the NeXT runs: 200 times a second of
   the NeXT's time and while waiting; returns 1 when the NeXT must stop */
int c1p_poll(void);
/* the NeXT's state for the 68k (C1NX_W_NEXT_STATE) */
void c1p_next_state(int state);

/* c1host.c: input from the ring, and the picture */
void c1h_key(int usage, int down);
void c1h_mouse(int dx, int dy);
void c1h_buttons(int buttons);
void c1h_video_reset(void);                     /* a new START: every line again */

/* c1platform.c: runs Previous until it stops (STOP, or it can't go on) */
int c1n_run(const char *config_file);
void c1n_reset(int cold);
void c1n_power_key(void);
int c1n_speed_percent(void);

/* c1file.c: the block files' cache, and its numbers */
void c1f_stats(uint32_t *reads, uint32_t *writes, uint32_t *hits);
void c1f_close_all(void);

/* c1_syscalls.c: files in memory */
#define C1FS_MAX    8
#define C1FS_RW     1   /* = C1NX_FILE_RW */
struct c1file {
    char name[128];
    uint8_t *data;
    size_t size;
    int flags;
    uint8_t *dirty;     /* a bit per 64 KB block */
    unsigned ndirty;
};
extern struct c1file c1fs[C1FS_MAX];
int c1fs_add(const char *name, size_t size, int flags);
int c1fs_find(const char *name);
int c1fs_next_dirty(int *file, size_t *off, size_t *len);
unsigned c1fs_dirty_count(void);

#endif
