/*
 * xmas_host.c -- the Christmas demo on the PC, for pictures before the
 * board: the GL calls go to the PC's Mesa (EGL, no window), and each frame
 * xmas.c asks for is written as XMAS_OUT<n>.ppm (default xmas-<n>.ppm).
 * Only the calls zzgl marshals are used by xmas.c, so the same frames are
 * what core 1 is sent; core 1's softpipe and the 565 overlay are not
 * modelled.  make host-shots builds and runs it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include "zzgl_enc.h"
#include "zzgl_platform.h"

static EGLDisplay edpy;
static EGLContext ectx;
static EGLSurface esurf;
static int fw, fh;

int
zzgl_platform_open(void *dpy, unsigned long win, int x, int y, int w, int h)
{
   static const EGLint cfg_attr[] = {
      EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
      EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE
   };
   PFNEGLGETPLATFORMDISPLAYEXTPROC get_display =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
   EGLint pb_attr[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
   EGLConfig cfg;
   EGLint n;

   (void)dpy; (void)win; (void)x; (void)y;
   edpy = get_display ? get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL) : EGL_NO_DISPLAY;
   if (edpy == EGL_NO_DISPLAY || !eglInitialize(edpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API) ||
       !eglChooseConfig(edpy, cfg_attr, &cfg, 1, &n) || n < 1) {
      fprintf(stderr, "xmas-host: no EGL\n");
      return -1;
   }
   esurf = eglCreatePbufferSurface(edpy, cfg, pb_attr);
   ectx = eglCreateContext(edpy, cfg, EGL_NO_CONTEXT, NULL);
   if (!ectx || !eglMakeCurrent(edpy, esurf, esurf, ectx)) {
      fprintf(stderr, "xmas-host: no context\n");
      return -1;
   }
   fw = w;
   fh = h;
   fprintf(stderr, "xmas-host: %s\n", (const char *)glGetString(GL_RENDERER));
   return 0;
}

void *
zzgl_GetProcAddress(const char *name)
{
   return (void *)eglGetProcAddress(name);
}

void zzgl_swap(void) { glFinish(); }
void zzgl_platform_frame(void) { }
void zzgl_platform_place(int x, int y) { (void)x; (void)y; }

void
zzgl_platform_close(void)
{
   eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
   eglTerminate(edpy);
}

/* the frame as PPM, top row first; XMAS_565=1 first reduces it to 5-6-5 as
   the Z3660's HDMI shows it */
void
xmas_host_shot(int n)
{
   const char *pre = getenv("XMAS_OUT") ? getenv("XMAS_OUT") : "xmas-";
   const int r565 = getenv("XMAS_565") != NULL;
   unsigned char *px = malloc((size_t)fw * fh * 3);
   char name[512];
   FILE *f;
   int y, i;

   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glReadPixels(0, 0, fw, fh, GL_RGB, GL_UNSIGNED_BYTE, px);
   if (r565)
      for (i = 0; i < fw * fh * 3; i++) {
         const int bits = i % 3 == 1 ? 6 : 5;
         const int v = px[i] >> (8 - bits);

         px[i] = (unsigned char)((v << (8 - bits)) | (v >> (2 * bits - 8)));
      }
   snprintf(name, sizeof(name), "%s%d.ppm", pre, n);
   if (!(f = fopen(name, "wb"))) {
      perror(name);
      exit(1);
   }
   fprintf(f, "P6\n%d %d\n255\n", fw, fh);
   for (y = fh - 1; y >= 0; y--)
      fwrite(px + (size_t)y * fw * 3, 1, (size_t)fw * 3, f);
   fclose(f);
   free(px);
   fprintf(stderr, "xmas-host: %s\n", name);
}
