/*
 * c1platform.c -- BMNeXT's src/port/platform.c for core 1: starts Previous
 * (BMNeXT's main_next.c), shows the NeXT's display and hands the 68k's
 * commands to it.  BMNeXT's menu (menu.c, osd.c), web UI, ROM search on the
 * card and network are not here: AMIX's front end (c1next) chooses the
 * machine, ROM and disks and writes them into previous.cfg before START.
 *
 * 200 times a second of the NeXT's time Previous calls the front end
 * (BMNeXT's gui_event.c, then c1n_tick() here as bmnext_tick()): the 68k's
 * commands and input (c1p_poll()), and, at the overlay's rate, the picture
 * (BMNeXT's screen.c into the frame buffer, c1host.c to the overlay).
 * STOP leaves Previous where it is (longjmp back to c1n_run()): the image
 * then only waits for a reload, as uae4arm's does.
 */
#include "main.h"
#include "configuration.h"
#include "reset.h"
#include "m68000.h"
#include "keymap.h"

#include <setjmp.h>
#include <stdlib.h>

#include BMNEXT_HOST_H
#include "bmnext.h"
#include "c1next.h"

static uint16_t *fb_pixels;
static int fb_pitch_px;
static jmp_buf stop_jmp;
static int running;
double bmnext_prof[PROF_KINDS];

/* ---- What BMNeXT's other port files ask of the platform -------------------- */

/* the disk light is not drawn (c1next shows the disk activity itself) */
int bmnext_disk_activity(void) { return 0; }
void bmnext_set_disk_activity(int on) { (void)on; }
void osd_draw_disk_status(void *fb, int pitch_px, int bits, int w, int h, const char *name,
                          int on, int writing)
{
    (void)fb; (void)pitch_px; (void)bits; (void)w; (void)h; (void)name; (void)on; (void)writing;
}

/* Previous's notices go to the log ring (c1next prints them) */
void osd_notify(const char *text)
{
    c1p_log(text);
    c1p_log("\n");
}

/* the menu is AMIX's: F12 does nothing here */
void bmnext_menu(void)
{
}

/* the power key (Fn+F10 on a Pi 400): the NeXT's own is on its keyboard */
void bmnext_request_power(int power_off)
{
    (void)power_off;
}

uint16_t *bmnext_framebuffer(int *pitch_px)
{
    *pitch_px = fb_pitch_px;
    return fb_pixels;
}

const char *bmnext_sd_root(void) { return "/"; }
double bmnext_refresh_rate(void) { return 60.0; }
int bmnext_vsync_locked(void) { return FALSE; }
void bmnext_idle(void) { bmnext_feed_silence(); }
void bmnext_osd_view(int on) { (void)on; }
void bmnext_video_settings_changed(void) { bmnext_screen_copy(TRUE); }
void bmnext_display_mode_changed(void) { }
int bmnext_pending_requests(void) { return 0; }
void bmnext_cold_reset(void) { Reset_Cold(); }
void bmnext_warm_reset(void) { Reset_Warm(); }

/* ---- The NeXT's ticks ---------------------------------------------------------- */

static void show_frame(void)
{
    bmnext_screen_copy(FALSE);
    host_video_present(FALSE);
}

void bmnext_tick(void)
{
    double t = host_time();

    if (c1p_poll())
        longjmp(stop_jmp, 1);
    (void)bmnext_menu_requested();
    show_frame();
    bmnext_prof[PROF_FRAMES] += host_time() - t;
}

/* The NeXT switched itself off or halted: wait for a key (or STOP), then
   main_next.c starts it again. */
void bmnext_wait_restart(const char *text)
{
    int usage, pressed;

    c1p_log(text);
    c1p_log("\n");
    c1p_next_state(1);
    for (;;) {
        if (c1p_poll())
            longjmp(stop_jmp, 1);
        bmnext_feed_silence();
        while (host_key_event(&usage, &pressed))
            if (pressed) {
                bmnext_release_keys();
                c1p_next_state(0);
                return;
            }
        c1p_idle_us(10000);
    }
}

int c1n_speed_percent(void)
{
    return running ? bmnext_speed_percent() : 0;
}

void c1n_reset(int cold)
{
    if (!running)
        return;
    if (cold)
        Reset_Cold();
    else
        Reset_Warm();
}

/* The NeXT keyboard's power key: what the Pi's F10 is (BMNeXT's keymap.c
   maps USB's F10 and Delete to it), pressed and released. */
void c1n_power_key(void)
{
    if (!running)
        return;
    bmnext_queue_key(0x43, 1);  /* USAGE_F10 */
    bmnext_queue_key(0x43, 0);
}

/* ---- Before Previous starts: what c1next cannot choose ------------------------ */

static void startup_settings(void)
{
    int i;

    /* no NeXTdimension (its i860 would need a core of its own) */
    for (i = 0; i < ND_MAX_BOARDS; i++)
        ConfigureParams.Dimension.board[i].bEnabled = false;
    ConfigureParams.Dimension.bI860Thread = false;
    ConfigureParams.Dimension.nConsoleSlot = 0;
    ConfigureParams.ConfigDialog.bShowConfigDialogAtStartup = false;
    ConfigureParams.Screen.bShowStatusbar = false;
    ConfigureParams.Screen.nMode = SCREEN_SINGLE;
    ConfigureParams.Screen.nSingleModeSlot = 0;
    bmnext_set_screen(BMNEXT_SCREEN_NEXT);
    ConfigureParams.Sound.bEnableSound = host_option_int("sound", 1) != 0;
    /* no network on core 1 yet (BMNeXT's nonet.c) */
    ConfigureParams.Ethernet.bEthernetConnected = false;
}

/* ---- Running ---------------------------------------------------------------------- */

/* Runs Previous with CONFIG_FILE (an in-memory file, c1_syscalls.c) until
   STOP (0) or until it cannot go on (-1, the reason in the log). */
int c1n_run(const char *config_file)
{
    static char cfg[FILENAME_MAX];
    const char *why = "Previous stopped";
    int pitch;

    if (host_video_init(BMNEXT_FB_W, BMNEXT_FB_H, &fb_pixels, &pitch) != 0) {
        c1p_log("c1next: no memory for the frame buffer\n");
        return -1;
    }
    fb_pitch_px = pitch / 2;
    memset(fb_pixels, 0, (size_t)BMNEXT_FB_H * pitch);
    bmnext_screen_init(fb_pixels, fb_pitch_px, NULL, 0);
    bmnext_sound_open();
    setenv("HOME", "/", 1);
    snprintf(cfg, sizeof(cfg), "%s", config_file);
    if (setjmp(stop_jmp)) {
        running = 0;
        c1p_log("c1next: stopped\n");
        return 0;
    }
    running = 1;
    bmnext_previous_run(cfg, startup_settings, &why);
    running = 0;
    c1p_next_state(3);
    c1p_log("c1next: ");
    c1p_log(why);
    c1p_log("\n");
    return -1;
}
