/*
 * c1host.c -- BMNeXT's src/host.h ("services the kernel provides to the
 * emulator") on the Z3660's core 1.  BMNeXT's port layer (src/port/) runs
 * Previous on top of these; on the Pi they are Circle's, here they are the
 * board's:
 *
 *   options    from the config text c1next writes (opt=name=value lines)
 *   time       the A9's global timer (core1_main.c)
 *   video      an RGB565 frame buffer for screen.c, copied as 0x00RRGGBB
 *              into the RTG overlay's back buffer, only the lines that
 *              changed, and flipped by core 0 at the next vblank
 *   sound      the board's HDMI ring, 48 kHz, ahead of its DMA
 *   input      the events c1next puts in the ring (USB HID usage codes)
 *
 * No helper core (the NeXTdimension's i860 stays off), no USB sticks, no
 * network, no Wi-Fi, no display modes.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "xil_io.h"
#include BMNEXT_HOST_H     /* BMNeXT's src/host.h (not Previous's host.h) */
#include "c1next.h"
#include "c1next_board.h"
#include "bench.h"

/* ---- Options --------------------------------------------------------------- */

#define MAX_OPTS 48
static struct { char name[32]; char value[96]; } opts[MAX_OPTS];
static int nopts;

const char *host_option(const char *name, const char *default_value)
{
    int i;

    for (i = 0; i < nopts; i++)
        if (!strcmp(opts[i].name, name))
            return opts[i].value;
    return default_value;
}

int host_option_int(const char *name, int default_value)
{
    const char *v = host_option(name, NULL);

    return v && *v ? atoi(v) : default_value;
}

double host_option_double(const char *name, double default_value)
{
    const char *v = host_option(name, NULL);

    return v && *v ? atof(v) : default_value;
}

int host_option_set(const char *name, const char *value)
{
    int i;

    for (i = 0; i < nopts; i++)
        if (!strcmp(opts[i].name, name))
            break;
    if (i == MAX_OPTS || strlen(name) >= sizeof(opts[0].name) || strlen(value) >= sizeof(opts[0].value))
        return 0;
    strcpy(opts[i].name, name);
    strcpy(opts[i].value, value);
    if (i == nopts)
        nopts++;
    return 1;
}

/* settings are c1next's to keep (AMIX has the files) */
int host_options_save(void)
{
    return 1;
}

/* ---- Time ------------------------------------------------------------------ */

double host_time(void)
{
    return (double)c1p_now_us() / 1e6;
}

/* Previous's Timing_Sync() sleeps here when the NeXT is ahead; the 68k's
   commands are seen meanwhile */
void host_sleep_us(unsigned us)
{
    while (us > 0) {
        const unsigned part = us > 5000 ? 5000 : us;

        c1p_idle_us(part);
        us -= part;
    }
}

void host_yield(void)
{
}

/* ---- No helper core --------------------------------------------------------- */

int host_helper_available(void) { return 0; }
int host_helper_start(void (*task)(void *), void *arg) { (void)task; (void)arg; return -1; }
int host_helper_busy(void) { return 0; }
int host_on_helper(void) { return 0; }
void host_helper_sleep_us(unsigned us) { c1p_idle_us(us); }

/* ---- Video ------------------------------------------------------------------ */

static uint16_t *fb;            /* screen.c's, RGB565 */
static int fb_w, fb_h;
static uint16_t *seen;          /* what the last present saw of each line */
static uint32_t *line_gen;      /* a line's generation: +1 when it changes */
static uint32_t *ovl_gen[2];    /* the generation each overlay buffer has of it */
static uint32_t line32[2048];

int host_video_init(int width, int height, uint16_t **pixels, int *pitch)
{
    if (!fb) {
        fb = calloc((size_t)width * height, 2);
        seen = calloc((size_t)width * height, 2);
        line_gen = calloc((size_t)height, 4);
        ovl_gen[0] = calloc((size_t)height, 4);
        ovl_gen[1] = calloc((size_t)height, 4);
        if (!fb || !seen || !line_gen || !ovl_gen[0] || !ovl_gen[1])
            return -1;
        fb_w = width;
        fb_h = height;
    }
    *pixels = fb;
    *pitch = fb_w * 2;
    return 0;
}

/* a new START, or the 68k moved the window: every line again */
void c1h_video_reset(void)
{
    int y;

    if (!fb)
        return;
    for (y = 0; y < fb_h; y++) {
        line_gen[y] = 1;
        ovl_gen[0][y] = ovl_gen[1][y] = 0;
    }
}

uint32_t *host_video_init32(int *pitch) { (void)pitch; return NULL; }
int host_video_depth(int bits) { (void)bits; return 16; }
void host_video_set_view(int x, int y, int w, int h, double aspect) { (void)x; (void)y; (void)w; (void)h; (void)aspect; }

static uint64_t next_frame_us;
static uint32_t last_pitch, last_row0;

static uint32_t rgb(uint16_t p)
{
    const uint32_t q = ((uint32_t)(p >> 11) << 19 | (uint32_t)(p >> 13) << 16) |
                       (((uint32_t)(p >> 5) & 63) << 10 | ((uint32_t)(p >> 9) & 3) << 8) |
                       (((uint32_t)p & 31) << 3 | (((uint32_t)p >> 2) & 7));

    return q ? q : 0x010101;    /* 0 is transparent in the overlay */
}

/* The frame buffer to the overlay: at most C1NX_W_OVL_FPS a second (the
   conversion is core 1's time, not the NeXT's); WAIT_VSYNC is ignored, the
   NeXT is paced by Previous's own clock. */
void host_video_present(int wait_vsync)
{
    volatile uint32_t *c1ld = (volatile uint32_t *)(c1p_board + C1LD_OFF);
    const uint32_t opitch = c1p_uget(C1NX_W_OVL_PITCH), row0 = c1p_uget(C1NX_W_OVL_ROW0);
    const uint32_t maxw = c1p_uget(C1NX_W_OVL_MAXW), maxh = c1p_uget(C1NX_W_OVL_MAXH);
    const uint32_t fps = c1p_uget(C1NX_W_OVL_FPS) ? c1p_uget(C1NX_W_OVL_FPS) : 25;
    const uint64_t now = c1p_now_us();
    int dbuf, b, x, y, w, h;
    uint32_t back;
    volatile uint8_t *dst;

    (void)wait_vsync;
    if (!fb || !opitch)
        return;                         /* no window yet */
    if (now < next_frame_us)
        return;
    next_frame_us = now + 1000000 / fps;
    if (opitch != last_pitch || row0 != last_row0) {
        last_pitch = opitch;
        last_row0 = row0;
        c1h_video_reset();
    }
    dbuf = (__builtin_bswap32(c1ld[C1LD_W_FEAT]) & C1LD_FEAT_OVL_FLIP) != 0;
    if (dbuf && c1ld[C1LD_W_FLIP] != 0) {   /* the last flip not taken yet: next time */
        c1p_uput(C1NX_W_SKIPPED, c1p_uget(C1NX_W_SKIPPED) + 1);
        return;
    }
    w = fb_w < (int)maxw ? fb_w : (int)maxw;
    h = fb_h < (int)maxh ? fb_h : (int)maxh;
    if (w > 2048 || (uint32_t)w * 4 > opitch)
        return;
    /* which lines changed since the last look */
    for (y = 0; y < h; y++) {
        uint16_t *s = fb + (size_t)y * fb_w, *o = seen + (size_t)y * fb_w;

        if (memcmp(s, o, (size_t)w * 2)) {
            memcpy(o, s, (size_t)w * 2);
            line_gen[y]++;
        }
    }
    b = dbuf && __builtin_bswap32(c1ld[C1LD_W_FRONT]) == 1 ? 1 : 0;   /* the back buffer */
    back = b ? C1NX_OVL1_OFF : C1NX_OVL0_OFF;
    dst = c1p_board + back + row0 * opitch;
    for (y = 0; y < h; y++) {
        const uint16_t *s;

        if (ovl_gen[b][y] == line_gen[y])
            continue;
        s = seen + (size_t)y * fb_w;
        for (x = 0; x < w; x++)
            line32[x] = rgb(s[x]);
        memcpy((void *)(dst + y * opitch), line32, (size_t)w * 4);
        ovl_gen[b][y] = line_gen[y];
    }
    if (dbuf)
        c1ld[C1LD_W_FLIP] = __builtin_bswap32(b ? 2 : 1);
    c1p_uput(C1NX_W_FRAMES, c1p_uget(C1NX_W_FRAMES) + 1);
    c1p_uput(C1NX_W_FRAME_US, (uint32_t)(c1p_now_us() - now));
}

/* ---- Sound: into the HDMI ring ahead of its DMA ------------------------------ */

#define RING        C1NX_HDMI_SIZE      /* bytes */
#define RATE        48000u
static struct {
    int open;
    uint32_t last;                      /* the DMA's position, last seen */
    uint64_t dma, wr;                   /* bytes played, written (counting from open) */
    int live;                           /* the DMA moves */
    uint64_t t0_us;                     /* without a DMA: the clock plays */
    unsigned latency;                   /* bytes kept ahead */
} snd;

static void dma_update(void)
{
    const uint32_t pos = Xil_In32(C1NX_HDMI_POS_REG) & ~3u;

    if (pos < RING) {
        if (pos != snd.last && snd.open)
            snd.live = 1;
        snd.dma += (pos + RING - snd.last) % RING;
        snd.last = pos;
    }
    if (!snd.live)                      /* no DMA (no HDMI sound): time plays it */
        snd.dma = (c1p_now_us() - snd.t0_us) * RATE / 1000000 * 4;
}

unsigned host_sound_open(unsigned freq, int channels, unsigned latency_frames)
{
    (void)freq;
    (void)channels;
    memset(&snd, 0, sizeof(snd));
    snd.last = Xil_In32(C1NX_HDMI_POS_REG) & ~3u;
    if (snd.last >= RING)
        snd.last = 0;
    snd.t0_us = c1p_now_us();
    /* asked for in 44.1 kHz frames; at most most of the ring */
    snd.latency = (unsigned)((uint64_t)latency_frames * RATE / 44100) * 4;
    if (snd.latency > RING - 3840)
        snd.latency = RING - 3840;
    if (snd.latency < 3840)
        snd.latency = 3840;
    memset((void *)(c1p_board + C1NX_HDMI_OFF), 0, RING);
    snd.wr = 0;
    snd.open = 1;
    return RATE;
}

void host_sound_close(void)
{
    snd.open = 0;
}

unsigned host_sound_free_frames(void)
{
    uint64_t queued;

    if (!snd.open)
        return 0;
    dma_update();
    if (snd.wr < snd.dma) {             /* ran dry */
        if (snd.live)
            c1p_uput(C1NX_W_UNDERRUNS, c1p_uget(C1NX_W_UNDERRUNS) + 1);
        snd.wr = snd.dma;
    }
    queued = snd.wr - snd.dma;
    return queued >= snd.latency ? 0 : (unsigned)(snd.latency - queued) / 4;
}

void host_sound_write(const int16_t *samples, unsigned frames)
{
    volatile uint32_t *ring = (volatile uint32_t *)(c1p_board + C1NX_HDMI_OFF);
    const uint32_t vol = c1p_uget(C1NX_W_VOLUME) ? c1p_uget(C1NX_W_VOLUME) : 256;
    unsigned i;

    if (!snd.open)
        return;
    dma_update();
    if (snd.wr < snd.dma)
        snd.wr = snd.dma;
    if (snd.wr + (uint64_t)frames * 4 > snd.dma + RING - 64)    /* never over the DMA */
        frames = (unsigned)((snd.dma + RING - 64 - snd.wr) / 4);
    for (i = 0; i < frames; i++) {
        const int32_t l = samples[i * 2] * (int32_t)vol >> 8, r = samples[i * 2 + 1] * (int32_t)vol >> 8;

        ring[(uint32_t)(snd.wr / 4 % (RING / 4))] = (uint32_t)(uint16_t)l | (uint32_t)(uint16_t)r << 16;
        snd.wr += 4;
    }
}

/* ---- Input ---------------------------------------------------------------------- */

#define KEYQ 128
static struct { uint16_t usage; uint8_t down; } keyq[KEYQ];
static unsigned keyq_head, keyq_tail;
static uint8_t keys_down[256];
static int mouse_dx, mouse_dy, mouse_buttons, mouse_seen;

void c1h_key(int usage, int down)
{
    if (usage <= 0 || usage > 255)
        return;
    keys_down[usage] = (uint8_t)(down != 0);
    if (keyq_tail - keyq_head < KEYQ) {
        keyq[keyq_tail % KEYQ].usage = (uint16_t)usage;
        keyq[keyq_tail % KEYQ].down = (uint8_t)(down != 0);
        keyq_tail++;
    }
}

void c1h_mouse(int dx, int dy)
{
    mouse_dx += dx;
    mouse_dy += dy;
    mouse_seen = 1;
}

void c1h_buttons(int buttons)
{
    mouse_buttons = buttons;
    mouse_seen = 1;
}

int host_key_event(int *usage, int *pressed)
{
    if (keyq_head == keyq_tail)
        return 0;
    *usage = keyq[keyq_head % KEYQ].usage;
    *pressed = keyq[keyq_head % KEYQ].down;
    keyq_head++;
    return 1;
}

int host_key_down(int usage)
{
    return usage > 0 && usage < 256 && keys_down[usage];
}

unsigned host_key_modifiers(void)
{
    unsigned m = 0;
    int i;

    for (i = 0; i < 8; i++)
        if (keys_down[0xE0 + i])
            m |= 1u << i;
    return m;
}

int host_mouse_read(int *dx, int *dy, int *buttons)
{
    *dx = mouse_dx;
    *dy = mouse_dy;
    *buttons = mouse_buttons;
    mouse_dx = mouse_dy = 0;
    return mouse_seen;
}

int host_pad_state(int pad) { (void)pad; return -1; }
int host_pad_axis(int pad, int axis) { (void)pad; (void)axis; return -1; }
int host_gpio_joystick(int port) { (void)port; return 0; }

/* ---- USB sticks: none ------------------------------------------------------------- */

unsigned host_usb_stick(int n) { (void)n; return 0; }
const char *host_usb_root(int n) { (void)n; return "USB:/"; }

/* ---- System ------------------------------------------------------------------------- */

void host_reboot(void) { c1p_log("c1next: reboot asked for (ignored)\n"); }
void host_power_off(void) { c1p_log("c1next: power off asked for (ignored)\n"); }
int host_network_address(char *address, unsigned size) { (void)address; (void)size; return 0; }
void host_network_status(char *text, unsigned size) { snprintf(text, size, "Off"); }
int host_run_in_background(void (*fn)(void *), void *arg) { (void)fn; (void)arg; return 0; }
int host_tcp_connect(const char *host, const char *port) { (void)host; (void)port; return -1; }
int host_tcp_recv(int c, void *b, unsigned n) { (void)c; (void)b; (void)n; return -1; }
int host_tcp_send(int c, const void *b, unsigned n) { (void)c; (void)b; (void)n; return -1; }
void host_tcp_close(int c) { (void)c; }
int host_udp_open(void) { return -1; }
int host_udp_send(int h, uint32_t ip, unsigned port, const void *d, unsigned n) { (void)h; (void)ip; (void)port; (void)d; (void)n; return -1; }
int host_udp_recv(int h, void *b, unsigned n, uint32_t *ip, unsigned *port) { (void)h; (void)b; (void)n; (void)ip; (void)port; return -1; }
void host_udp_close(int h) { (void)h; }
int host_dns_server(uint32_t *ip) { (void)ip; return 0; }

void host_cpu_status(unsigned *mhz, unsigned *celsius)
{
    *mhz = c1p_cpu_hz() / 1000000;
    *celsius = 0;
}

void host_video_times(double *tasks, double *log, double *picture)
{
    *tasks = *log = *picture = 0;
}

int host_wifi_scan(struct host_wifi_ap *aps, int max) { (void)aps; (void)max; return -1; }
const char *host_model_name(void) { return "Z3660 core 1"; }

void host_display_size(int *width, int *height)
{
    *width = (int)c1p_uget(C1NX_W_OVL_MAXW);
    *height = (int)c1p_uget(C1NX_W_OVL_MAXH);
}

int host_display_match_rate(double fps) { (void)fps; return 0; }
int host_display_resolution_choice(void) { return 0; }

void host_log(const char *message)
{
    c1p_log(message);
    c1p_log("\n");
}

int host_log_destination(void) { return HOST_LOG_UART; }
int host_set_log_destination(int destination) { (void)destination; return 1; }
