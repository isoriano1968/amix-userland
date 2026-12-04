/*
 * xmas.c -- a Christmas demo for AMIX on the Amiga 3000: every pixel is
 * computed on the Z3660's ARM core 1 (xmasfx.c in amix-gate's
 * firmware/core1/zzgl, the effect ZFX_XMAS); the 68060 opens the window,
 * hands core 1 the logos once, then sends one command a frame (the time and
 * the music's level) and mixes the music.  Night sky with twinkling stars
 * and parallax snow, snowy hills scrolling by, copper bars behind the AMIX
 * logo waving as a banner, a 3D Christmas tree with chasing lights, a plasma
 * tribute to Sun Microsystems and Commodore-Amiga, and a sine scroller with
 * the greetings.  The music (mkmod.py) is our own arrangement of two
 * public-domain carols.
 *
 *   xmas [module]     Esc, q or a mouse click quits
 *
 * Files from the working directory: amix.tga (the AMIX logo), the module
 * (xmas.mod), and logos/sun.tga if it is there (a local file, not part of
 * the package; without it the tribute is set in our own letters).
 * libmikmod plays the module on the board's HDMI, else on Paula.  On any
 * way out (keys, click, window closed, SIGTERM, SIGINT, SIGHUP) the music
 * stops, the HDMI goes silent and core 1's session is closed.
 *
 * XMAS_SECONDS=n stops after n seconds and prints the frame rate;
 * XMAS_START=n starts at second n; XMAS_W, XMAS_H: the window (640x480).
 * Built with -DXMAS_HOST (xmas_host.c) it computes chosen moments on the PC
 * with the same xmasfx.c and writes them to files.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/time.h>
#include "zzfx.h"
#ifndef XMAS_HOST
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <mikmod.h>
#include "zzgl_enc.h"
#include "zzgl_platform.h"
#endif

static int W = 640, H = 480;

/* TGA, uncompressed 24 or 32 bits, as RGBA bytes with the top row first
   (*w x *h, malloc'ed); NULL if the file is not there or not such a TGA */
static unsigned char *
load_tga(const char *file, int *w_out, int *h_out)
{
   unsigned char head[18], *d, *rgba;
   unsigned w, h, bytes, size, x, y;
   FILE *f = fopen(file, "rb");

   if (!f)
      return NULL;
   if (fread(head, 1, sizeof(head), f) != sizeof(head) || head[2] != 2 || (head[16] != 24 && head[16] != 32)) {
      fprintf(stderr, "xmas: %s: not an uncompressed true-colour TGA\n", file);
      fclose(f);
      return NULL;
   }
   w = head[13] * 256 + head[12];
   h = head[15] * 256 + head[14];
   bytes = head[16] / 8;
   size = w * h * bytes;
   fseek(f, head[0], SEEK_CUR);
   d = malloc(size ? size : 1);
   rgba = malloc((size_t)w * h * 4 + 4);
   if (!d || !rgba || !w || !h || w > 1024 || h > 1024 || fread(d, 1, size, f) != size) {
      fprintf(stderr, "xmas: %s: short or too big\n", file);
      fclose(f);
      free(d);
      free(rgba);
      return NULL;
   }
   fclose(f);
   for (y = 0; y < h; y++) {
      const unsigned sy = head[17] & 0x20 ? y : h - 1 - y;      /* bottom row first unless bit 5 */

      for (x = 0; x < w; x++) {
         const unsigned char *s = d + (sy * w + x) * bytes;
         unsigned char *o = rgba + (y * w + x) * 4;

         o[0] = s[2];
         o[1] = s[1];
         o[2] = s[0];
         o[3] = bytes == 4 ? s[3] : 255;
      }
   }
   free(d);
   *w_out = (int)w;
   *h_out = (int)h;
   return rgba;
}

/* a logo to the effect (none: 0 x 0, it uses its letters) */
static void
send_logo(int slot, const char *file)
{
   int w = 0, h = 0;
   unsigned char *rgba = load_tga(file, &w, &h);

#ifdef XMAS_HOST
   xmasfx_image(slot, w, h, rgba);
#else
   zzgl_effect_image(ZFX_XMAS, slot, w, h, rgba);
#endif
   free(rgba);
}

static void
send_logos(void)
{
   if (access("amix.tga", R_OK) < 0)
      fprintf(stderr, "xmas: no amix.tga, the AMIX title in letters\n");
   send_logo(XMASFX_AMIX, "amix.tga");
   send_logo(XMASFX_SUN, "logos/sun.tga");      /* optional, local */
}

#ifdef XMAS_HOST
/* the PC: the moments XMAS_SHOTS names (seconds, comma separated), at the
   music level XMAS_LEVEL (0..1, default 0: the scene at rest) */
extern void xmas_host_shot(const uint32_t *fb, int w, int h, int n);

int
main(void)
{
   const char *e;
   const float level = (e = getenv("XMAS_LEVEL")) ? (float)atof(e) : 0;
   uint32_t *fb;
   char *list, *p;
   int n = 0;

   if ((e = getenv("XMAS_W")))
      W = atoi(e);
   if ((e = getenv("XMAS_H")))
      H = atoi(e);
   fb = malloc((size_t)W * H * 4);
   if (!fb || W < 16 || H < 16)
      return 1;
   send_logos();
   list = strdup((e = getenv("XMAS_SHOTS")) ? e : "5,30,50");
   for (p = strtok(list, ","); p; p = strtok(NULL, ","), n++) {
      xmasfx_frame(fb, W, H, (float)atof(p), level);
      xmas_host_shot(fb, W, H, n);
   }
   free(list);
   free(fb);
   return 0;
}

#else /* AMIX */

#define LEVELS 64
#define HEARD 0.5f                      /* the driver mixes this far ahead of the speaker */

static Display *dpy;
static Window win;
static int win_x, win_y;
static MODULE *module;
static Atom wm_delete;
static volatile sig_atomic_t stop_sig;
static int cleaned, music_on;
static struct { float t, level; } levels[LEVELS];      /* what was mixed when */
static int level_n;

static float
now(void)
{
   static struct timeval t0;
   struct timeval t;

   gettimeofday(&t, NULL);
   if (!t0.tv_sec)
      t0 = t;
   return (float)(t.tv_sec - t0.tv_sec) + (float)(t.tv_usec - t0.tv_usec) * 1e-6f;
}

/* the music off (the driver silences the HDMI ring), then core 1's session
   closed and the overlay off: on every way out, once */
static void
cleanup(void)
{
   if (cleaned)
      return;
   cleaned = 1;
   if (module) {
      Player_Stop();
      Player_Free(module);
      module = NULL;
   }
   if (music_on)
      MikMod_Exit();
   music_on = 0;
   zzgl_sound_close();                  /* silence, should the driver not have */
   zzgl_platform_close();
}

/* a signal only asks the frame loop to stop; should the loop not get there
   (core 1 not answering), the alarm cleans up from here and leaves */
static void
on_alarm(int s)
{
   (void)s;
   signal(SIGALRM, SIG_DFL);
   alarm(3);                            /* a cleanup that hangs too: SIGALRM's default ends us */
   cleanup();
   _exit(1);
}

static void
on_signal(int s)
{
   stop_sig = s;
   signal(SIGALRM, on_alarm);
   alarm(2);
}

static int
on_xio(Display *d)
{
   (void)d;
   cleanup();
   _exit(1);
   return 0;
}

static void
start_music(const char *file)
{
   static const char *const drivers[] = { "hdmi", "paula", "amix" };
   unsigned k;

   if (access(file, R_OK) < 0) {
      fprintf(stderr, "xmas: no %s, no music\n", file);
      return;
   }
   MikMod_RegisterDriver(&drv_hdmi);
   MikMod_RegisterDriver(&drv_paula);
   MikMod_RegisterDriver(&drv_amix);
   MikMod_RegisterAllLoaders();
   for (k = 0; k < sizeof(drivers) / sizeof(drivers[0]); k++) {
      md_device = MikMod_DriverFromAlias((CHAR *)drivers[k]);
      if (md_device && !MikMod_Init(""))
         break;
      md_device = 0;
   }
   if (k == sizeof(drivers) / sizeof(drivers[0])) {
      fprintf(stderr, "xmas: no sound (%s)\n", MikMod_strerror(MikMod_errno));
      return;
   }
   music_on = 1;
   module = Player_Load((CHAR *)file, 32, 0);
   if (!module) {
      fprintf(stderr, "xmas: %s: %s\n", file, MikMod_strerror(MikMod_errno));
      return;
   }
   module->wrap = 1;
   module->loop = 1;
   Player_Start(module);
}

/* how loud the voices just mixed are, 0..1: each voice's swing around its
   sample position times its volume */
static float
mixed_level(void)
{
   float sum = 0;
   int k;

   if (!module || module->numchn < 1)
      return 0;
   for (k = 0; k < module->numchn; k++)
      sum += (float)Voice_RealVolume((SBYTE)k) * (float)Voice_GetVolume((SBYTE)k) * (1.0f / (65535.0f * 256.0f));
   sum *= 3.0f / module->numchn;
   return sum > 1 ? 1 : sum;
}

/* the level of what is heard at time t (mixed HEARD earlier): quick to
   rise, falling over a quarter of a second */
static float
heard_level(float t)
{
   static float shown, last_t;
   float lv = 0;
   int k;

   levels[level_n % LEVELS].t = t;
   levels[level_n % LEVELS].level = mixed_level();
   level_n++;
   for (k = 1; k < LEVELS && k <= level_n; k++)
      if (levels[(level_n - k) % LEVELS].t <= t - HEARD) {
         lv = levels[(level_n - k) % LEVELS].level;
         break;
      }
   shown -= (t - last_t) * 4;
   last_t = t;
   if (shown < lv)
      shown = lv;
   return shown < 0 ? 0 : shown;
}

/* 1: leave */
static int
events(float t)
{
   static float next_look;
   XEvent ev;

   /* follow the window: dtwm moves its frame without telling us */
   if (t >= next_look) {
      Window child;
      int nx, ny;

      next_look = t + 0.2f;
      if (XTranslateCoordinates(dpy, win, RootWindow(dpy, DefaultScreen(dpy)), 0, 0, &nx, &ny, &child) &&
          (nx != win_x || ny != win_y)) {
         win_x = nx;
         win_y = ny;
         zzgl_platform_place(nx, ny);
      }
   }
   while (XPending(dpy)) {
      XNextEvent(dpy, &ev);
      if (ev.type == KeyPress) {
         const KeySym k = XLookupKeysym(&ev.xkey, 0);

         if (k == XK_Escape || k == XK_q)
            return 1;
      } else if (ev.type == ButtonPress) {
         return 1;
      } else if (ev.type == ClientMessage && (Atom)ev.xclient.data.l[0] == wm_delete) {
         return 1;
      } else if (ev.type == DestroyNotify) {
         return 1;
      }
   }
   return 0;
}

static void
open_window(void)
{
   XSetWindowAttributes swa;
   XSizeHints hints;
   XEvent ev;
   Window child;
   int scr, x, y;

   dpy = XOpenDisplay(NULL);
   if (!dpy) {
      fprintf(stderr, "xmas: cannot open the X display\n");
      exit(1);
   }
   XSetIOErrorHandler(on_xio);
   scr = DefaultScreen(dpy);
   swa.border_pixel = 0;
   swa.background_pixel = BlackPixel(dpy, scr);
   swa.event_mask = KeyPressMask | ButtonPressMask | StructureNotifyMask | ExposureMask;
   win = XCreateWindow(dpy, RootWindow(dpy, scr), 0, 0, W, H, 0, CopyFromParent, InputOutput, CopyFromParent,
                       CWBorderPixel | CWBackPixel | CWEventMask, &swa);
   hints.flags = PSize | PMinSize | PMaxSize;
   hints.width = hints.min_width = hints.max_width = W;
   hints.height = hints.min_height = hints.max_height = H;
   XSetStandardProperties(dpy, win, "AMIX Christmas", "AMIX Christmas", None, NULL, 0, &hints);
   wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
   XSetWMProtocols(dpy, win, &wm_delete, 1);
   XMapWindow(dpy, win);
   do
      XNextEvent(dpy, &ev);
   while (ev.type != MapNotify);
   if (!XTranslateCoordinates(dpy, win, RootWindow(dpy, scr), 0, 0, &x, &y, &child))
      x = y = 0;
   win_x = x;
   win_y = y;
   if (zzgl_platform_open(dpy, win, x, y, W, H) != 0) {
      fprintf(stderr, "xmas: no GL on the Z3660's core 1\n");
      exit(1);
   }
   atexit(cleanup);
}

int
main(int argc, char **argv)
{
   const char *e;
   const float start = (e = getenv("XMAS_START")) ? (float)atof(e) : 0;
   const float seconds = (e = getenv("XMAS_SECONDS")) ? (float)atof(e) : 0;
   float t0;
   long frames = 0;

   if ((e = getenv("XMAS_W")))
      W = atoi(e);
   if ((e = getenv("XMAS_H")))
      H = atoi(e);
   signal(SIGTERM, on_signal);
   signal(SIGINT, on_signal);
   signal(SIGHUP, on_signal);
   open_window();
   send_logos();
   start_music(argc > 1 ? argv[1] : "xmas.mod");
   t0 = now();
   while (!stop_sig) {
      const float t = now();

      if (events(t))
         break;
      if (module)
         MikMod_Update();
      zzgl_effect_run(ZFX_XMAS, start + t - t0, heard_level(t));
      zzgl_platform_frame();
      frames++;
      if (seconds > 0 && t - t0 >= seconds) {
         printf("xmas: %ld frames in %.1f s: %.1f fps\n", frames, t - t0, frames / (t - t0));
         break;
      }
   }
   cleanup();
   alarm(0);
   return stop_sig ? 1 : 0;
}
#endif
