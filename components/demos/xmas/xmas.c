/*
 * xmas.c -- a Christmas demo for AMIX on the Amiga 3000: the 68060 moves
 * everything and mixes the music, the GL on the Z3660's ARM core 1 (zzgl)
 * draws it.  Night sky with twinkling stars and parallax snow, snowy hills
 * scrolling by, copper bars behind the AMIX logo waving as a banner, a 3D
 * Christmas tree with chasing lights, a plasma tribute to Sun Microsystems
 * and Commodore-Amiga, and a sine scroller with the greetings.  Every shape
 * and the font are made here; the music (mkmod.py) is our own arrangement of
 * two public-domain carols.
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
 * Built with -DXMAS_HOST (xmas_host.c) it renders chosen moments to files.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <signal.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/time.h>
#include <GL/gl.h>
#include "zzgl_enc.h"
#include "zzgl_platform.h"
#ifndef XMAS_HOST
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <mikmod.h>
#endif

#define PI 3.14159265f
#define VH 480.0f                       /* the picture is laid out 480 units high */

/* the GL, by name from zzgl */
#define GL_FUNCS(X) \
   X(void, Enable, (GLenum)) X(void, Disable, (GLenum)) X(void, BlendFunc, (GLenum, GLenum)) \
   X(void, BindTexture, (GLenum, GLuint)) X(void, GenTextures, (GLsizei, GLuint *)) \
   X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
   X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
   X(void, TexParameteri, (GLenum, GLenum, GLint)) X(void, TexEnvi, (GLenum, GLenum, GLint)) \
   X(void, Clear, (GLbitfield)) X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
   X(void, MatrixMode, (GLenum)) X(void, LoadIdentity, (void)) \
   X(void, Ortho, (GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble)) \
   X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, ShadeModel, (GLenum)) \
   X(void, EnableClientState, (GLenum)) X(void, DisableClientState, (GLenum)) \
   X(void, VertexPointer, (GLint, GLenum, GLsizei, const void *)) \
   X(void, ColorPointer, (GLint, GLenum, GLsizei, const void *)) \
   X(void, TexCoordPointer, (GLint, GLenum, GLsizei, const void *)) \
   X(void, DrawArrays, (GLenum, GLint, GLsizei))

#define X(ret, name, args) static ret (*gl_##name) args;
GL_FUNCS(X)
#undef X

static int W = 640, H = 480;
static float VW;                        /* the width in layout units: 480 * W / H */
static float T;                         /* the demo's time, seconds */

/* ------------------------------------------------------------------ maths */

#define SINES 1024
static float sine[SINES + 1];

static void
init_sine(void)
{
   int i;

   /* by the recurrence: no fsin (the 060 traps on it) and no table file */
   double c = cos(2 * 3.14159265358979 / SINES), s = sin(2 * 3.14159265358979 / SINES), x = 1, y = 0, t;

   for (i = 0; i <= SINES; i++) {
      sine[i] = (float)y;
      t = x * c - y * s;
      y = x * s + y * c;
      x = t;
   }
}

static float
ssin(float a)
{
   float f = a * (SINES / (2 * PI));
   int i;

   f -= (float)SINES * (float)(int)(f / SINES);
   if (f < 0)
      f += SINES;
   i = (int)f;
   f -= (float)i;
   i &= SINES - 1;
   return sine[i] + (sine[i + 1] - sine[i]) * f;
}

static float scos(float a) { return ssin(a + PI / 2); }

static float
fract(float v)
{
   return v - (float)(int)v + (v < 0 && v != (float)(int)v ? 1.0f : 0.0f);
}

static float
clampf(float v, float a, float b)
{
   return v < a ? a : v > b ? b : v;
}

static float
smooth(float a, float b, float v)
{
   v = clampf((v - a) / (b - a), 0, 1);
   return v * v * (3 - 2 * v);
}

/* a fixed pseudo-random number for i, 0..1 */
static float
rnd(unsigned i)
{
   i = (i ^ 61) ^ (i >> 16);
   i *= 9;
   i ^= i >> 4;
   i *= 0x27d4eb2d;
   i ^= i >> 15;
   return (float)(i & 0xFFFFFF) / (float)0x1000000;
}

/* ------------------------------------------------------------------ batches */

enum { TX_NONE, TX_SPRITES, TX_FONT, TX_AMIX, TX_SUN, TX_PLASMA, NB_TEX };
enum { BL_OFF, BL_ALPHA, BL_ADD };

#define MAXV 6144
static GLfloat bv[MAXV * 2], bt[MAXV * 2];
static GLubyte bc[MAXV * 4];
static int bn, cur_tex = -1, cur_blend = -1, want_tex, want_blend;
static GLuint tex[NB_TEX];
static int have_tex[NB_TEX];

static void
flush(void)
{
   if (!bn)
      return;
   if (want_blend != cur_blend) {
      if (want_blend == BL_OFF) {
         gl_Disable(GL_BLEND);
      } else {
         gl_Enable(GL_BLEND);
         gl_BlendFunc(GL_SRC_ALPHA, want_blend == BL_ADD ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
      }
      cur_blend = want_blend;
   }
   if (want_tex != cur_tex) {
      if (want_tex == TX_NONE) {
         gl_Disable(GL_TEXTURE_2D);
         gl_DisableClientState(GL_TEXTURE_COORD_ARRAY);
      } else {
         if (cur_tex <= TX_NONE) {
            gl_Enable(GL_TEXTURE_2D);
            gl_EnableClientState(GL_TEXTURE_COORD_ARRAY);
         }
         gl_BindTexture(GL_TEXTURE_2D, tex[want_tex]);
      }
      cur_tex = want_tex;
   }
   gl_VertexPointer(2, GL_FLOAT, 0, bv);
   gl_ColorPointer(4, GL_UNSIGNED_BYTE, 0, bc);
   if (cur_tex != TX_NONE)
      gl_TexCoordPointer(2, GL_FLOAT, 0, bt);
   gl_DrawArrays(GL_TRIANGLES, 0, bn);
   bn = 0;
}

static void
use(int t, int blend)
{
   if (t != want_tex || blend != want_blend)
      flush();
   want_tex = t;
   want_blend = blend;
}

typedef struct { float x, y, u, v; GLubyte c[4]; } VTX;

static void
vtx(const VTX *p)
{
   if (bn >= MAXV)
      flush();
   bv[bn * 2] = p->x;
   bv[bn * 2 + 1] = p->y;
   bt[bn * 2] = p->u;
   bt[bn * 2 + 1] = p->v;
   memcpy(bc + bn * 4, p->c, 4);
   bn++;
}

static void
tri(const VTX *a, const VTX *b, const VTX *c)
{
   if (bn + 3 > MAXV)
      flush();
   vtx(a);
   vtx(b);
   vtx(c);
}

static void
quad4(const VTX *a, const VTX *b, const VTX *c, const VTX *d)
{
   tri(a, b, c);
   tri(a, c, d);
}

static void
setc(GLubyte *c, float r, float g, float b, float a)
{
   c[0] = (GLubyte)(clampf(r, 0, 1) * 255);
   c[1] = (GLubyte)(clampf(g, 0, 1) * 255);
   c[2] = (GLubyte)(clampf(b, 0, 1) * 255);
   c[3] = (GLubyte)(clampf(a, 0, 1) * 255);
}

/* an axis-aligned rectangle: colours top and bottom, texture u0 v0 u1 v1 */
static void
rect(float x0, float y0, float x1, float y1, const float *top, const float *bot, float u0, float v0, float u1, float v1)
{
   VTX a, b, c, d;

   a.x = x0; a.y = y0; a.u = u0; a.v = v0; setc(a.c, top[0], top[1], top[2], top[3]);
   b.x = x1; b.y = y0; b.u = u1; b.v = v0; setc(b.c, top[0], top[1], top[2], top[3]);
   c.x = x1; c.y = y1; c.u = u1; c.v = v1; setc(c.c, bot[0], bot[1], bot[2], bot[3]);
   d.x = x0; d.y = y1; d.u = u0; d.v = v1; setc(d.c, bot[0], bot[1], bot[2], bot[3]);
   quad4(&a, &b, &c, &d);
}

/* a sprite of the atlas centred at x, y, size s, turned by a */
static void
sprite(int which, float x, float y, float s, float a, float r, float g, float b, float al)
{
   const float u0 = (which % 8) * 32 / 256.0f, v0 = (64 + (which / 8) * 32) / 128.0f;
   const float du = 31 / 256.0f, dv = 31 / 128.0f, hu = 0.5f / 256, hv = 0.5f / 128;
   const float ca = scos(a) * s * 0.5f, sa = ssin(a) * s * 0.5f;
   VTX p[4];
   int k;

   for (k = 0; k < 4; k++)
      setc(p[k].c, r, g, b, al);
   p[0].x = x - ca + sa; p[0].y = y - sa - ca; p[0].u = u0 + hu; p[0].v = v0 + hv;
   p[1].x = x + ca + sa; p[1].y = y + sa - ca; p[1].u = u0 + du; p[1].v = v0 + hv;
   p[2].x = x + ca - sa; p[2].y = y + sa + ca; p[2].u = u0 + du; p[2].v = v0 + dv;
   p[3].x = x - ca - sa; p[3].y = y - sa + ca; p[3].u = u0 + hu; p[3].v = v0 + dv;
   quad4(&p[0], &p[1], &p[2], &p[3]);
}

enum { SP_DOT, SP_FLAKE, SP_GLOW, SP_STAR, SP_SPARKLE };

/* ------------------------------------------------------------------ textures */

static void
upload(int n, int w, int h, const unsigned char *rgba, int filter)
{
   gl_GenTextures(1, &tex[n]);
   gl_BindTexture(GL_TEXTURE_2D, tex[n]);
   gl_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
   gl_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
   gl_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
   gl_TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
   gl_TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
   have_tex[n] = 1;
}

/* our font: 5x7 letters, drawn into 16x16 cells with an outline */
static const char *const glyphs[][8] = {
   { " ", "     ", "     ", "     ", "     ", "     ", "     ", "     " },
   { "!", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "     ", "  #  " },
   { "'", "  #  ", "  #  ", " #   ", "     ", "     ", "     ", "     " },
   { "(", "   # ", "  #  ", " #   ", " #   ", " #   ", "  #  ", "   # " },
   { ")", " #   ", "  #  ", "   # ", "   # ", "   # ", "  #  ", " #   " },
   { "*", "     ", "# # #", " ### ", "#####", " ### ", "# # #", "     " },
   { "+", "     ", "  #  ", "  #  ", "#####", "  #  ", "  #  ", "     " },
   { ",", "     ", "     ", "     ", "     ", "  ## ", "  #  ", " #   " },
   { "-", "     ", "     ", "     ", " ### ", "     ", "     ", "     " },
   { ".", "     ", "     ", "     ", "     ", "     ", " ##  ", " ##  " },
   { "/", "    #", "   # ", "   # ", "  #  ", " #   ", " #   ", "#    " },
   { "0", " ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### " },
   { "1", "  #  ", " ##  ", "# #  ", "  #  ", "  #  ", "  #  ", "#####" },
   { "2", " ### ", "#   #", "    #", "  ## ", " #   ", "#    ", "#####" },
   { "3", "#### ", "    #", "    #", " ### ", "    #", "    #", "#### " },
   { "4", "   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # " },
   { "5", "#####", "#    ", "#### ", "    #", "    #", "#   #", " ### " },
   { "6", "  ## ", " #   ", "#    ", "#### ", "#   #", "#   #", " ### " },
   { "7", "#####", "    #", "   # ", "  #  ", "  #  ", " #   ", " #   " },
   { "8", " ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### " },
   { "9", " ### ", "#   #", "#   #", " ####", "    #", "   # ", " ##  " },
   { ":", "     ", " ##  ", " ##  ", "     ", " ##  ", " ##  ", "     " },
   { "?", " ### ", "#   #", "    #", "   # ", "  #  ", "     ", "  #  " },
   { "&", " ##  ", "#  # ", "# #  ", " #   ", "# # #", "#  # ", " ## #" },
   { "A", "  #  ", " # # ", "#   #", "#   #", "#####", "#   #", "#   #" },
   { "B", "#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### " },
   { "C", " ### ", "#   #", "#    ", "#    ", "#    ", "#   #", " ### " },
   { "D", "###  ", "#  # ", "#   #", "#   #", "#   #", "#  # ", "###  " },
   { "E", "#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####" },
   { "F", "#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#    " },
   { "G", " ### ", "#   #", "#    ", "# ###", "#   #", "#   #", " ####" },
   { "H", "#   #", "#   #", "#   #", "#####", "#   #", "#   #", "#   #" },
   { "I", " ### ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### " },
   { "J", "  ###", "   # ", "   # ", "   # ", "   # ", "#  # ", " ##  " },
   { "K", "#   #", "#  # ", "# #  ", "##   ", "# #  ", "#  # ", "#   #" },
   { "L", "#    ", "#    ", "#    ", "#    ", "#    ", "#    ", "#####" },
   { "M", "#   #", "## ##", "# # #", "# # #", "#   #", "#   #", "#   #" },
   { "N", "#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #" },
   { "O", " ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
   { "P", "#### ", "#   #", "#   #", "#### ", "#    ", "#    ", "#    " },
   { "Q", " ### ", "#   #", "#   #", "#   #", "# # #", "#  # ", " ## #" },
   { "R", "#### ", "#   #", "#   #", "#### ", "# #  ", "#  # ", "#   #" },
   { "S", " ####", "#    ", "#    ", " ### ", "    #", "    #", "#### " },
   { "T", "#####", "  #  ", "  #  ", "  #  ", "  #  ", "  #  ", "  #  " },
   { "U", "#   #", "#   #", "#   #", "#   #", "#   #", "#   #", " ### " },
   { "V", "#   #", "#   #", "#   #", "#   #", "#   #", " # # ", "  #  " },
   { "W", "#   #", "#   #", "#   #", "# # #", "# # #", "# # #", " # # " },
   { "X", "#   #", "#   #", " # # ", "  #  ", " # # ", "#   #", "#   #" },
   { "Y", "#   #", "#   #", " # # ", "  #  ", "  #  ", "  #  ", "  #  " },
   { "Z", "#####", "    #", "   # ", "  #  ", " #   ", "#    ", "#####" },
};
#define NGLYPHS ((int)(sizeof(glyphs) / sizeof(glyphs[0])))
static signed char glyph_of[128];

static void
make_font(void)
{
   static unsigned char img[256 * 64 * 4];
   static unsigned char on[16][16];
   int g, x, y, dx, dy;

   memset(img, 0, sizeof(img));
   memset(glyph_of, 0, sizeof(glyph_of));
   for (g = 0; g < NGLYPHS; g++) {
      const int cx = (g % 16) * 16, cy = (g / 16) * 16;

      glyph_of[(unsigned char)glyphs[g][0][0]] = (signed char)g;
      memset(on, 0, sizeof(on));
      for (y = 0; y < 7; y++)
         for (x = 0; x < 5; x++)
            if (glyphs[g][1 + y][x] == '#')
               for (dy = 0; dy < 2; dy++)
                  for (dx = 0; dx < 2; dx++)
                     on[1 + y * 2 + dy][3 + x * 2 + dx] = 1;
      for (y = 0; y < 16; y++)
         for (x = 0; x < 16; x++) {
            unsigned char *p = img + ((cy + y) * 256 + cx + x) * 4;
            int edge = 0;

            if (on[y][x]) {
               /* a little bevel: the top left of each stroke lighter */
               const int lit = (y > 0 && !on[y - 1][x]) || (x > 0 && !on[y][x - 1]);
               const int dark = (y < 15 && !on[y + 1][x]) || (x < 15 && !on[y][x + 1]);

               p[0] = p[1] = p[2] = lit ? 255 : dark ? 170 : 225;
               p[3] = 255;
               continue;
            }
            for (dy = -1; dy <= 1; dy++)
               for (dx = -1; dx <= 1; dx++)
                  if (y + dy >= 0 && y + dy < 16 && x + dx >= 0 && x + dx < 16 && on[y + dy][x + dx])
                     edge = 1;
            /* the outline and a shadow down right */
            if (edge || (y > 1 && x > 1 && on[y - 2][x - 2])) {
               p[0] = p[1] = p[2] = 0;
               p[3] = edge ? 230 : 140;
            }
         }
   }
   for (g = 'a'; g <= 'z'; g++)
      glyph_of[g] = glyph_of[g - 32];
   upload(TX_FONT, 256, 64, img, GL_LINEAR);
}

/* the sprites, 32x32 each at row 64 of a 256x128 atlas (rows 0..63 unused);
   only polynomials per sample: the 060 traps on exp, sin and atan */
#define AT_H 128.0f

static void
make_sprites(void)
{
   static unsigned char img[256 * 128 * 4];
   float arm[6][2], branch[6][2][2], star[10][2];
   int s, x, y, sx, sy, k;

   for (k = 0; k < 6; k++) {
      const float a = k * PI / 3 + PI / 6;

      arm[k][0] = scos(a);
      arm[k][1] = ssin(a);
      branch[k][0][0] = scos(a - PI / 3);
      branch[k][0][1] = ssin(a - PI / 3);
      branch[k][1][0] = scos(a + PI / 3);
      branch[k][1][1] = ssin(a + PI / 3);
   }
   for (k = 0; k < 10; k++) {
      const float a = k * PI / 5, r = (k & 1) ? 0.40f : 0.95f;

      star[k][0] = ssin(a) * r;
      star[k][1] = -scos(a) * r;
   }
   memset(img, 0, sizeof(img));
   for (s = 0; s <= SP_SPARKLE; s++)
      for (y = 0; y < 32; y++)
         for (x = 0; x < 32; x++) {
            unsigned char *p = img + ((64 + y) * 256 + s * 32 + x) * 4;
            float a = 0;

            /* 4x4 samples a pixel */
            for (sy = 0; sy < 4; sy++)
               for (sx = 0; sx < 4; sx++) {
                  const float px = (x + (sx + 0.5f) / 4 - 16) / 15.0f, py = (y + (sy + 0.5f) / 4 - 16) / 15.0f;
                  const float r2 = px * px + py * py;
                  float v = 0;

                  if (s == SP_DOT) {
                     v = r2 < 1 ? (1 - r2) * (1 - r2) * 1.4f : 0;
                  } else if (s == SP_GLOW) {
                     const float q = r2 < 1 ? 1 - r2 : 0;

                     v = q * q * q * q * 1.1f;
                  } else if (s == SP_SPARKLE) {
                     const float ax = clampf(1 - fabsf(px) * 14, 0, 1), ay = clampf(1 - fabsf(py) * 14, 0, 1);
                     const float lx = clampf(1 - fabsf(px), 0, 1), ly = clampf(1 - fabsf(py), 0, 1);
                     const float c = r2 < 0.04f ? 1 - r2 / 0.04f : 0;

                     v = ax * ly * ly + ay * lx * lx + c;
                  } else if (s == SP_STAR) {
                     /* inside the ten-cornered outline: crossings of a ray to the right */
                     int in = 0, i, j;

                     for (i = 0, j = 9; i < 10; j = i++)
                        if ((star[i][1] > py) != (star[j][1] > py) &&
                            px < (star[j][0] - star[i][0]) * (py - star[i][1]) / (star[j][1] - star[i][1]) + star[i][0])
                           in = !in;
                     v = (float)in;
                  } else if (s == SP_FLAKE) {
                     /* six arms with two pairs of branches each */
                     int b, side;

                     for (k = 0; k < 6; k++) {
                        const float dx = arm[k][0], dy = arm[k][1];
                        const float along = px * dx + py * dy, across = fabsf(-px * dy + py * dx);

                        if (along > 0 && along < 0.95f && across < 0.07f)
                           v = 1;
                        for (b = 0; b < 2; b++) {
                           const float at = b ? 0.62f : 0.40f, len = b ? 0.22f : 0.30f;
                           const float qx = px - dx * at, qy = py - dy * at;

                           for (side = 0; side < 2; side++) {
                              const float bx = branch[k][side][0], by = branch[k][side][1];
                              const float al = qx * bx + qy * by, ac = fabsf(-qx * by + qy * bx);

                              if (al > 0 && al < len && ac < 0.06f)
                                 v = 1;
                           }
                        }
                     }
                     if (r2 < 0.02f)
                        v = 1;
                  }
                  a += clampf(v, 0, 1);
               }
            p[0] = p[1] = p[2] = 255;
            p[3] = (unsigned char)(a / 16 * 255);
         }
   upload(TX_SPRITES, 256, 128, img, GL_LINEAR);
}

/* TGA, uncompressed 24 or 32 bits, into RGBA with the top row first; w and h
   powers of two for the GL: the picture is centred in the next larger one */
static int img_w[NB_TEX], img_h[NB_TEX], tex_w[NB_TEX], tex_h[NB_TEX];

static int
load_tga(int n, const char *file)
{
   unsigned char head[18], *d, *rgba;
   unsigned w, h, bytes, size, x, y, tw = 1, th = 1;
   FILE *f = fopen(file, "rb");

   if (!f)
      return -1;
   if (fread(head, 1, sizeof(head), f) != sizeof(head) || head[2] != 2 || (head[16] != 24 && head[16] != 32)) {
      fprintf(stderr, "xmas: %s: not an uncompressed true-colour TGA\n", file);
      fclose(f);
      return -1;
   }
   w = head[13] * 256 + head[12];
   h = head[15] * 256 + head[14];
   bytes = head[16] / 8;
   size = w * h * bytes;
   fseek(f, head[0], SEEK_CUR);
   while (tw < w)
      tw <<= 1;
   while (th < h)
      th <<= 1;
   d = malloc(size);
   rgba = calloc((size_t)tw * th, 4);
   if (!d || !rgba || w > 1024 || h > 1024 || fread(d, 1, size, f) != size) {
      fprintf(stderr, "xmas: %s: short or too big\n", file);
      fclose(f);
      free(d);
      free(rgba);
      return -1;
   }
   fclose(f);
   for (y = 0; y < h; y++) {
      const unsigned sy = head[17] & 0x20 ? y : h - 1 - y;      /* bottom row first unless bit 5 */

      for (x = 0; x < w; x++) {
         const unsigned char *s = d + (sy * w + x) * bytes;
         unsigned char *o = rgba + (y * tw + x) * 4;

         o[0] = s[2];
         o[1] = s[1];
         o[2] = s[0];
         o[3] = bytes == 4 ? s[3] : 255;
      }
   }
   upload(n, (int)tw, (int)th, rgba, GL_LINEAR);
   img_w[n] = (int)w;
   img_h[n] = (int)h;
   tex_w[n] = (int)tw;
   tex_h[n] = (int)th;
   free(d);
   free(rgba);
   return 0;
}

/* ------------------------------------------------------------------ text */

static float
text_width(const char *s, float size)
{
   return (float)strlen(s) * size * 0.75f;
}

/* one letter, size units high, top colour and bottom colour */
static void
letter(int c, float x, float y, float size, const float *top, const float *bot)
{
   const int g = (c >= 0 && c < 128) ? glyph_of[c] : 0;
   const float u0 = (g % 16) * 16 / 256.0f, v0 = (g / 16) * 16 / 64.0f;

   if (g <= 0)
      return;
   use(TX_FONT, BL_ALPHA);
   rect(x - size * 0.1f, y, x + size * 0.9f, y + size, top, bot, u0, v0, u0 + 16 / 256.0f, v0 + 16 / 64.0f);
}

static void
text(const char *s, float x, float y, float size, const float *top, const float *bot)
{
   for (; *s; s++, x += size * 0.75f)
      letter(*s, x, y, size, top, bot);
}

static void
text_centred(const char *s, float y, float size, const float *top, const float *bot)
{
   text(s, (VW - text_width(s, size)) / 2, y, size, top, bot);
}

/* ------------------------------------------------------------------ 3D */

typedef struct { float x, y, z; } V3;

static float rot_c, rot_s, tilt_c, tilt_s, cam_d, focal, cen_x, cen_y;

static void
view(float yaw, float tilt, float dist, float fov_units, float cx, float cy)
{
   rot_c = scos(yaw);
   rot_s = ssin(yaw);
   tilt_c = scos(tilt);
   tilt_s = ssin(tilt);
   cam_d = dist;
   focal = fov_units;
   cen_x = cx;
   cen_y = cy;
}

/* model -> view space (y up, z towards the viewer) */
static V3
xform(V3 p)
{
   V3 r, o;

   r.x = p.x * rot_c + p.z * rot_s;
   r.z = -p.x * rot_s + p.z * rot_c;
   r.y = p.y;
   o.x = r.x;
   o.y = r.y * tilt_c - r.z * tilt_s;
   o.z = r.y * tilt_s + r.z * tilt_c;
   return o;
}

static V3
xform_dir(V3 n)
{
   return xform(n);
}

/* view space -> layout units; returns the scale at that depth */
static float
project(V3 v, float *sx, float *sy)
{
   const float k = focal / (cam_d - v.z);

   *sx = cen_x + v.x * k;
   *sy = cen_y - v.y * k;
   return k;
}

static int
faces_viewer(V3 p, V3 n)
{
   return n.x * -p.x + n.y * -p.y + n.z * (cam_d - p.z) > 0;
}

static V3
v3(float x, float y, float z)
{
   V3 v;

   v.x = x;
   v.y = y;
   v.z = z;
   return v;
}

static V3
norm(V3 v)
{
   const float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);

   return l > 0 ? v3(v.x / l, v.y / l, v.z / l) : v;
}

static float
lambert(V3 n)
{
   static const V3 L = { -0.45f, 0.55f, 0.70f };
   const float d = n.x * L.x + n.y * L.y + n.z * L.z;

   return d > 0 ? d : 0;
}

static void
pv(VTX *o, V3 v, float r, float g, float b, float a)
{
   project(v, &o->x, &o->y);
   o->u = o->v = 0;
   setc(o->c, r, g, b, a);
}

/* ------------------------------------------------------------------ scenery */

static float fade = 1;                  /* the current scene's opacity */

static void
draw_sky(void)
{
   static const float c0[4] = { 0.01f, 0.02f, 0.09f, 1 }, c1[4] = { 0.05f, 0.06f, 0.24f, 1 },
                      c2[4] = { 0.30f, 0.17f, 0.38f, 1 };

   use(TX_NONE, BL_OFF);
   rect(0, 0, VW, 230, c0, c1, 0, 0, 0, 0);
   rect(0, 230, VW, 380, c1, c2, 0, 0, 0, 0);
}

static void
draw_stars(void)
{
   int i;

   use(TX_SPRITES, BL_ADD);
   for (i = 0; i < 110; i++) {
      const int layer = i % 3;
      const float speed = 2.0f + layer * 4.0f;
      const float x = fract(rnd(i * 3) - T * speed / (VW + 20)) * (VW + 20) - 10;
      const float y = rnd(i * 3 + 1) * 300;
      const float tw = 0.55f + 0.45f * ssin(T * (1.5f + rnd(i * 3 + 2) * 4) + i);
      const float s = 3.0f + layer * 2.0f + (i % 17 == 0 ? 5 : 0);

      sprite(SP_DOT, x, y, s, 0, 0.8f, 0.85f, 1, tw);
      if (i % 17 == 0)
         sprite(SP_SPARKLE, x, y, 18 * tw, T * 0.3f, 0.7f, 0.8f, 1, tw * 0.8f);
   }
}

/* the moon, low on the right */
static void
draw_moon(void)
{
   const float x = VW * 0.82f, y = 92;

   use(TX_SPRITES, BL_ADD);
   sprite(SP_GLOW, x, y, 190, 0, 0.5f, 0.55f, 0.75f, 0.55f);
   use(TX_SPRITES, BL_ALPHA);
   sprite(SP_DOT, x, y, 62, 0, 1, 0.97f, 0.85f, 1);
   sprite(SP_DOT, x + 9, y - 6, 54, 0, 0.03f, 0.05f, 0.18f, 0.55f);     /* a crescent's shadow */
}

static float
hill(int layer, float x)
{
   const float base = layer ? 418 : 372;

   return base - (layer ? 22 : 34) * (0.5f + 0.5f * ssin(x * 0.011f + layer * 2.0f)) -
          (layer ? 10 : 18) * (0.5f + 0.5f * ssin(x * 0.027f + 1.3f + layer));
}

/* the far hill with its pines, then the near one, scrolling at their own speed */
static void
draw_hills(int layer)
{
   const float speed = layer ? 60 : 22, off = T * speed, step = 16;
   const float top_far[4] = { 0.55f, 0.60f, 0.78f, 1 }, bot_far[4] = { 0.30f, 0.33f, 0.52f, 1 };
   const float top_near[4] = { 0.97f, 0.98f, 1.0f, 1 }, bot_near[4] = { 0.66f, 0.72f, 0.88f, 1 };
   const float *tc = layer ? top_near : top_far, *bc2 = layer ? bot_near : bot_far;
   float x;

   use(TX_NONE, BL_OFF);
   for (x = -fract(off / step) * step; x < VW + step; x += step) {
      VTX a, b, c, d;
      const float y0 = hill(layer, x + off), y1 = hill(layer, x + step + off);

      a.x = x; a.y = y0; setc(a.c, tc[0], tc[1], tc[2], 1);
      b.x = x + step; b.y = y1; setc(b.c, tc[0], tc[1], tc[2], 1);
      c.x = x + step; c.y = VH; setc(c.c, bc2[0], bc2[1], bc2[2], 1);
      d.x = x; d.y = VH; setc(d.c, bc2[0], bc2[1], bc2[2], 1);
      a.u = a.v = b.u = b.v = c.u = c.v = d.u = d.v = 0;
      quad4(&a, &b, &c, &d);
   }
   if (layer)
      return;
   /* pines on the far hill: dark triangles, every 70 units of the landscape */
   {
      const float first = (float)(int)(off / 70) * 70;

      for (x = first; x < off + VW + 70; x += 70) {
         const int id = (int)(x / 70);
         const float px = x - off + rnd(id) * 40, h = 26 + rnd(id + 7) * 26, base = hill(0, px + off) + 4;
         int k;

         for (k = 0; k < 3; k++) {
            VTX a, b, c;
            const float yb = base - k * h * 0.28f, w = h * (0.42f - k * 0.1f);

            a.x = px; a.y = yb - h * 0.55f; setc(a.c, 0.10f, 0.20f, 0.25f, 1);
            b.x = px + w; b.y = yb; setc(b.c, 0.12f, 0.24f, 0.30f, 1);
            c.x = px - w; c.y = yb; setc(c.c, 0.12f, 0.24f, 0.30f, 1);
            a.u = a.v = b.u = b.v = c.u = c.v = 0;
            tri(&a, &b, &c);
         }
         /* a window's light in some of the valley's houses */
         if (id % 3 == 0) {
            const float hx = px + 30, hy = hill(0, hx + off) + 6;
            const float wall[4] = { 0.20f, 0.14f, 0.20f, 1 }, lit[4] = { 1, 0.80f, 0.35f, 1 };

            rect(hx - 9, hy - 12, hx + 9, hy, wall, wall, 0, 0, 0, 0);
            rect(hx - 4, hy - 9, hx + 1, hy - 4, lit, lit, 0, 0, 0, 0);
            {
               VTX a, b, c;

               a.x = hx; a.y = hy - 21; setc(a.c, 0.9f, 0.92f, 1, 1);
               b.x = hx + 12; b.y = hy - 11; setc(b.c, 0.7f, 0.75f, 0.9f, 1);
               c.x = hx - 12; c.y = hy - 11; setc(c.c, 0.7f, 0.75f, 0.9f, 1);
               a.u = a.v = b.u = b.v = c.u = c.v = 0;
               tri(&a, &b, &c);
            }
         }
      }
   }
}

/* snow: layer 0 far and small, 1 middle, 2 near flakes; positions follow
   from the time alone, so the picture does not depend on the frame rate */
static void
draw_snow(int layer)
{
   static const int count[3] = { 140, 90, 22 };
   static const float size[3] = { 3.0f, 6.0f, 12.0f }, speed[3] = { 26, 52, 105 };
   const float wind = 18 * ssin(T * 0.23f) + 10;
   int i;

   use(TX_SPRITES, BL_ALPHA);
   for (i = 0; i < count[layer]; i++) {
      const unsigned id = (unsigned)(layer * 1000 + i);
      const float sp = speed[layer] * (0.75f + 0.5f * rnd(id * 5));
      const float range = VH + 40;
      const float y = fract(rnd(id * 5 + 1) + T * sp / range) * range - 20;
      const float sway = 14 * (layer + 1) * ssin(T * (0.8f + rnd(id * 5 + 2)) + i);
      const float x = fract(rnd(id * 5 + 3) + (T * wind * (layer + 1) * 0.5f + sway) / (VW + 40)) * (VW + 40) - 20;
      const float s = size[layer] * (0.7f + 0.6f * rnd(id * 5 + 4));
      const float a = layer == 0 ? 0.55f : layer == 1 ? 0.8f : 0.95f;

      if (layer == 2)
         sprite(SP_FLAKE, x, y, s * 1.6f, T * (rnd(id) - 0.5f) * 2, 1, 1, 1, a);
      else
         sprite(SP_DOT, x, y, s, 0, 0.92f, 0.95f, 1, a);
   }
}

/* ------------------------------------------------------------------ copper */

static void
copper_bar(float y, float h, float r, float g, float b, float a)
{
   const float mid[4] = { r, g, b, a }, edge[4] = { r * 0.15f, g * 0.15f, b * 0.15f, a };
   const float hi[4] = { 0.5f + r * 0.5f, 0.5f + g * 0.5f, 0.5f + b * 0.5f, a };

   rect(0, y - h, VW, y - h * 0.2f, edge, mid, 0, 0, 0, 0);
   rect(0, y - h * 0.2f, VW, y, mid, hi, 0, 0, 0, 0);
   rect(0, y, VW, y + h * 0.2f, hi, mid, 0, 0, 0, 0);
   rect(0, y + h * 0.2f, VW, y + h, mid, edge, 0, 0, 0, 0);
}

/* bars on a turning drum: the far half first, so the near ones pass in front */
static void
draw_copper(float centre, float amp)
{
   static const float col[7][3] = {
      { 0.95f, 0.10f, 0.12f }, { 0.10f, 0.75f, 0.25f }, { 1.0f, 0.78f, 0.15f }, { 0.85f, 0.88f, 0.95f },
      { 0.95f, 0.10f, 0.12f }, { 0.10f, 0.75f, 0.25f }, { 1.0f, 0.78f, 0.15f }
   };
   int pass, i;

   use(TX_NONE, BL_ALPHA);
   for (pass = 0; pass < 2; pass++)
      for (i = 0; i < 7; i++) {
         const float ang = T * 1.6f + i * (2 * PI / 7);
         const float depth = scos(ang);

         if ((depth >= 0) != pass)
            continue;
         copper_bar(centre + ssin(ang) * amp, 9 + 4 * depth, col[i][0] * (0.6f + 0.4f * depth),
                    col[i][1] * (0.6f + 0.4f * depth), col[i][2] * (0.6f + 0.4f * depth), fade * (0.55f + 0.45f * depth));
      }
}

/* thin lines of changing colour, as the copper did between screen parts */
static void
draw_copper_lines(float y)
{
   int i;

   use(TX_NONE, BL_OFF);
   for (i = 0; i < 3; i++) {
      const float p = T * 2 + i * 1.2f;
      const float c[4] = { 0.5f + 0.5f * ssin(p), 0.5f + 0.5f * ssin(p + 2.1f), 0.5f + 0.5f * ssin(p + 4.2f), 1 };
      const float d[4] = { c[0] * 0.4f, c[1] * 0.4f, c[2] * 0.4f, 1 };

      rect(0, y + i * 3, VW, y + i * 3 + 2, c, d, 0, 0, 0, 0);
   }
}

/* ------------------------------------------------------------------ the AMIX banner */

static void
draw_banner(float cx, float cy, float w)
{
   enum { GX = 18, GY = 6 };
   const float h = w * (have_tex[TX_AMIX] ? (float)img_h[TX_AMIX] / img_w[TX_AMIX] : 0.35f);
   const float yaw = 0.55f * ssin(T * 0.5f), tilt = 0.12f * ssin(T * 0.37f);
   const float us = have_tex[TX_AMIX] ? (float)img_w[TX_AMIX] / tex_w[TX_AMIX] : 1;
   const float vs = have_tex[TX_AMIX] ? (float)img_h[TX_AMIX] / tex_h[TX_AMIX] : 1;
   static VTX grid[2][GY + 1][GX + 1];
   int pass, i, j;

   view(yaw, tilt, 4.0f, 520, cx, cy);
   for (pass = 0; pass < 2; pass++) {
      const float border = pass == 0 ? 1.08f : 1.0f;

      for (j = 0; j <= GY; j++)
         for (i = 0; i <= GX; i++) {
            const float fx = (float)i / GX - 0.5f, fy = (float)j / GY - 0.5f;
            const float wave = 0.10f * ssin(fx * 5.0f - T * 2.6f) * (0.4f + fx + 0.5f);
            const float slope = 0.5f * scos(fx * 5.0f - T * 2.6f);
            const V3 p = xform(v3(fx * w / 100 * border, -fy * h / 100 * border, wave));
            const float light = 0.72f + 0.28f * clampf(lambert(norm(xform_dir(v3(-slope, 0, 1)))), 0, 1);
            VTX *o = &grid[pass][j][i];

            if (pass == 0) {
               const float gold = 0.5f + 0.5f * ssin(T * 3 + fx * 6);

               pv(o, p, (0.75f + 0.25f * gold) * light, (0.12f + 0.45f * gold) * light, 0.08f * light, fade);
            } else {
               pv(o, p, light, light, light, fade);
            }
            o->u = (fx + 0.5f) * us;
            o->v = (fy + 0.5f) * vs;
         }
      use(pass == 0 || !have_tex[TX_AMIX] ? TX_NONE : TX_AMIX, BL_ALPHA);
      for (j = 0; j < GY; j++)
         for (i = 0; i < GX; i++)
            quad4(&grid[pass][j][i], &grid[pass][j][i + 1], &grid[pass][j + 1][i + 1], &grid[pass][j + 1][i]);
   }
   if (!have_tex[TX_AMIX]) {
      static const float t[4] = { 0.30f, 0.28f, 0.26f, 1 }, b[4] = { 0.15f, 0.14f, 0.13f, 1 };

      text_centred("AMIX", cy - 40, 80, t, b);
   }
}

/* "MERRY CHRISTMAS", the letters bouncing one after the other */
static void
draw_title(const char *s, float y, float size)
{
   const float x0 = (VW - text_width(s, size)) / 2;
   int i;

   for (i = 0; s[i]; i++) {
      const float b = ssin(T * 4 - i * 0.45f);
      const float top[4] = { 1, 0.95f, 0.6f, fade }, bot[4] = { 0.95f, 0.15f + 0.2f * b, 0.1f, fade };

      letter(s[i], x0 + i * size * 0.75f, y - (b > 0 ? b * 14 : 0), size, top, bot);
   }
}

/* ------------------------------------------------------------------ the tree */

#define TIERS 4
static const struct { float y0, y1, r; } tier[TIERS] = {
   { -1.05f, 0.25f, 1.20f }, { -0.50f, 0.78f, 0.98f }, { 0.02f, 1.28f, 0.74f }, { 0.52f, 1.72f, 0.50f }
};
#define SEGS 18

static float
tree_radius(float y)
{
   float r = 0;
   int k;

   for (k = 0; k < TIERS; k++)
      if (y >= tier[k].y0 && y <= tier[k].y1) {
         const float rr = tier[k].r * (tier[k].y1 - y) / (tier[k].y1 - tier[k].y0);

         if (rr > r)
            r = rr;
      }
   return r;
}

static void
draw_cone(int k)
{
   const float y0 = tier[k].y0, y1 = tier[k].y1, r = tier[k].r, ym = y0 + (y1 - y0) * 0.16f, rm = r * 0.84f;
   const float slope = r / (y1 - y0);
   int i;

   use(TX_NONE, BL_ALPHA);
   for (i = 0; i < SEGS; i++) {
      const float a0 = i * 2 * PI / SEGS, a1 = (i + 1) * 2 * PI / SEGS, am = (a0 + a1) / 2;
      const V3 n = norm(xform_dir(v3(ssin(am), slope, scos(am))));
      const V3 tip = xform(v3(0, y1, 0));
      const V3 m0 = xform(v3(ssin(a0) * rm, ym, scos(a0) * rm)), m1 = xform(v3(ssin(a1) * rm, ym, scos(a1) * rm));
      const V3 b0 = xform(v3(ssin(a0) * r, y0 - (i & 1) * 0.05f, scos(a0) * r));
      const V3 b1 = xform(v3(ssin(a1) * r, y0 - ((i + 1) & 1) * 0.05f, scos(a1) * r));
      const float l = 0.30f + 0.70f * lambert(n), shade = 0.8f + 0.2f * (k / (float)TIERS);
      VTX t, p0, p1, q0, q1;

      if (!faces_viewer(m0, n))
         continue;
      pv(&t, tip, 0.10f * l, 0.42f * l * shade + 0.05f, 0.14f * l, fade);
      pv(&p0, m0, 0.07f * l, 0.34f * l * shade, 0.10f * l, fade);
      pv(&p1, m1, 0.07f * l, 0.34f * l * shade, 0.10f * l, fade);
      tri(&t, &p0, &p1);
      /* the snow on the branches' tips */
      pv(&q0, b0, 0.80f * l + 0.15f, 0.85f * l + 0.15f, 0.95f * l + 0.1f, fade);
      pv(&q1, b1, 0.80f * l + 0.15f, 0.85f * l + 0.15f, 0.95f * l + 0.1f, fade);
      quad4(&p0, &p1, &q1, &q0);
   }
}

static void
draw_trunk(void)
{
   int i;

   use(TX_NONE, BL_ALPHA);
   for (i = 0; i < 10; i++) {
      const float a0 = i * 2 * PI / 10, a1 = (i + 1) * 2 * PI / 10, am = (a0 + a1) / 2;
      const V3 n = norm(xform_dir(v3(ssin(am), 0, scos(am))));
      const V3 p0 = xform(v3(ssin(a0) * 0.17f, -1.45f, scos(a0) * 0.17f)), p1 = xform(v3(ssin(a1) * 0.17f, -1.45f, scos(a1) * 0.17f));
      const V3 q0 = xform(v3(ssin(a0) * 0.17f, -0.9f, scos(a0) * 0.17f)), q1 = xform(v3(ssin(a1) * 0.17f, -0.9f, scos(a1) * 0.17f));
      const float l = 0.3f + 0.7f * lambert(n);
      VTX a, b, c, d;

      if (!faces_viewer(p0, n))
         continue;
      pv(&a, q0, 0.40f * l, 0.24f * l, 0.12f * l, fade);
      pv(&b, q1, 0.40f * l, 0.24f * l, 0.12f * l, fade);
      pv(&c, p1, 0.30f * l, 0.17f * l, 0.08f * l, fade);
      pv(&d, p0, 0.30f * l, 0.17f * l, 0.08f * l, fade);
      quad4(&a, &b, &c, &d);
   }
}

/* a box with a ribbon: half size s at x, z on the ground, turned by its own a */
static void
draw_present(float x, float z, float s, float h, float a, const float *col)
{
   static const int face[6][4] = {
      { 0, 1, 2, 3 }, { 5, 4, 7, 6 }, { 4, 0, 3, 7 }, { 1, 5, 6, 2 }, { 3, 2, 6, 7 }, { 4, 5, 1, 0 }
   };
   static const float fn[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { -1, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
   V3 c[8], wn;
   int f, k;
   const float ca = scos(a), sa = ssin(a), y0 = -1.45f;

   for (k = 0; k < 8; k++) {
      const float lx = (k & 1) ^ ((k >> 1) & 1) ? s : -s, lz = k < 4 ? s : -s, ly = (k & 2) ? y0 + h : y0;

      c[k] = xform(v3(x + lx * ca + lz * sa, ly, z - lx * sa + lz * ca));
   }
   use(TX_NONE, BL_ALPHA);
   for (f = 0; f < 6; f++) {
      const float nx = fn[f][0] * ca + fn[f][2] * sa, nz = -fn[f][0] * sa + fn[f][2] * ca;
      float l;
      VTX q[4];

      wn = norm(xform_dir(v3(nx, fn[f][1], nz)));
      if (!faces_viewer(c[face[f][0]], wn))
         continue;
      l = 0.35f + 0.65f * lambert(wn);
      for (k = 0; k < 4; k++)
         pv(&q[k], c[face[f][k]], col[0] * l, col[1] * l, col[2] * l, fade);
      quad4(&q[0], &q[1], &q[2], &q[3]);
      /* the ribbon across the middle of the face */
      {
         VTX r[4];
         const float rl = 0.45f + 0.55f * l;

         {
            V3 e0 = c[face[f][0]], e1 = c[face[f][1]], e2 = c[face[f][2]], e3 = c[face[f][3]];
            V3 p[4];
            const float t0 = 0.42f, t1 = 0.58f;

            p[0] = v3(e0.x + (e1.x - e0.x) * t0, e0.y + (e1.y - e0.y) * t0, e0.z + (e1.z - e0.z) * t0);
            p[1] = v3(e0.x + (e1.x - e0.x) * t1, e0.y + (e1.y - e0.y) * t1, e0.z + (e1.z - e0.z) * t1);
            p[2] = v3(e3.x + (e2.x - e3.x) * t1, e3.y + (e2.y - e3.y) * t1, e3.z + (e2.z - e3.z) * t1);
            p[3] = v3(e3.x + (e2.x - e3.x) * t0, e3.y + (e2.y - e3.y) * t0, e3.z + (e2.z - e3.z) * t0);
            for (k = 0; k < 4; k++)
               pv(&r[k], p[k], 1.0f * rl, 0.85f * rl, 0.3f * rl, fade);
            quad4(&r[0], &r[1], &r[2], &r[3]);
         }
      }
   }
}

static void
draw_tree(float cx, float cy, float units)
{
   static const float pcol[3][3] = { { 0.85f, 0.10f, 0.12f }, { 0.15f, 0.35f, 0.85f }, { 0.20f, 0.65f, 0.25f } };
   static const float px[3] = { 0.95f, -0.85f, 0.15f }, pz[3] = { 0.45f, 0.55f, 1.15f };
   static const float bcol[4][3] = { { 1, 0.15f, 0.15f }, { 1, 0.80f, 0.20f }, { 0.35f, 0.55f, 1 }, { 0.92f, 0.92f, 1 } };
   const float yaw = T * 0.55f;
   int k, i, pass;

   view(yaw, 0.20f, 6.5f, units, cx, cy);
   /* presents behind the tree, the tree, presents in front */
   for (pass = 0; pass < 2; pass++) {
      if (pass == 1) {
         draw_trunk();
         for (k = 0; k < TIERS; k++)
            draw_cone(k);
      }
      for (i = 0; i < 3; i++) {
         const V3 c = xform(v3(px[i], -1.2f, pz[i]));

         if ((c.z > 0) == pass)
            draw_present(px[i], pz[i], 0.24f - i * 0.03f, 0.40f - i * 0.06f, i * 0.7f, pcol[i]);
      }
   }
   /* baubles on the side facing us, each with its own sparkle */
   for (i = 0; i < 34; i++) {
      const float y = -0.95f + rnd(i * 7) * 2.45f, a = rnd(i * 7 + 1) * 2 * PI;
      const float r = tree_radius(y) * 0.92f;
      const V3 p = xform(v3(ssin(a) * r, y, scos(a) * r)), n = xform_dir(v3(ssin(a), 0.3f, scos(a)));
      const float *c = bcol[i & 3];
      float sx, sy, k2;

      if (r <= 0 || !faces_viewer(p, n))
         continue;
      k2 = project(p, &sx, &sy);
      use(TX_SPRITES, BL_ALPHA);
      sprite(SP_DOT, sx, sy, 0.17f * k2, 0, c[0], c[1], c[2], fade);
      sprite(SP_DOT, sx - 0.02f * k2, sy - 0.02f * k2, 0.06f * k2, 0, 1, 1, 1, 0.8f * fade);
   }
   /* the chain of lights winding down, a light running along it */
   use(TX_SPRITES, BL_ADD);
   for (i = 0; i < 70; i++) {
      const float u = i / 70.0f, y = 1.62f - u * 2.6f, a = u * 7 * PI;
      const float r = tree_radius(y) + 0.03f;
      const V3 p = xform(v3(ssin(a) * r, y, scos(a) * r)), n = xform_dir(v3(ssin(a), 0.4f, scos(a)));
      const float on = 0.35f + 0.65f * smooth(0.6f, 1.0f, ssin(T * 5 - u * 30));
      float sx, sy;

      if (r <= 0.03f || !faces_viewer(p, n))
         continue;
      project(p, &sx, &sy);
      sprite(SP_GLOW, sx, sy, 26 * on, 0, 1, 0.75f, 0.35f, on * fade);
      sprite(SP_DOT, sx, sy, 6, 0, 1, 0.95f, 0.8f, fade);
   }
   /* the star on top: turning with the tree, a halo that breathes */
   {
      const V3 top = xform(v3(0, 1.92f, 0));
      const float pulse = 0.75f + 0.25f * ssin(T * 3), turn = scos(yaw * 2);
      float sx, sy, k2;

      k2 = project(top, &sx, &sy);
      use(TX_SPRITES, BL_ADD);
      sprite(SP_GLOW, sx, sy, k2 * 1.6f * pulse, 0, 1, 0.85f, 0.4f, fade);
      sprite(SP_SPARKLE, sx, sy, k2 * 1.5f * pulse, T * 0.5f, 1, 0.95f, 0.7f, fade);
      use(TX_SPRITES, BL_ALPHA);
      {
         /* squeezed by its turn: the star's flat face seen from the side */
         const float s = k2 * 0.42f, w = s * (0.25f + 0.75f * fabsf(turn));
         const float u0 = SP_STAR * 32 / 256.0f, v0 = 64 / 128.0f, du = 31 / 256.0f, dv = 31 / 128.0f;
         const float c0[4] = { 1, 0.95f, 0.55f, fade }, c1[4] = { 1, 0.65f, 0.1f, fade };

         rect(sx - w / 2, sy - s / 2, sx + w / 2, sy + s / 2, c0, c1, u0, v0, u0 + du, v0 + dv);
      }
   }
}

/* ------------------------------------------------------------------ plasma */

static unsigned char plasma_img[64 * 64 * 4];
static unsigned char plasma_pal[256][4];

static void
make_plasma(void)
{
   int i;

   for (i = 0; i < 256; i++) {
      const float f = i / 255.0f;
      /* deep red, gold, a dark gap, deep green, gold again */
      float r = 0.5f + 0.5f * ssin(f * 2 * PI), g = 0.5f + 0.5f * ssin(f * 2 * PI + 2.4f), b = 0.10f;
      const float shine = smooth(0.85f, 1.0f, 0.5f + 0.5f * ssin(f * 6 * PI));

      r = r * 0.75f + shine * 0.25f;
      g = g * 0.55f + shine * 0.3f;
      plasma_pal[i][0] = (unsigned char)(clampf(r, 0, 1) * 255);
      plasma_pal[i][1] = (unsigned char)(clampf(g, 0, 1) * 255);
      plasma_pal[i][2] = (unsigned char)(clampf(b + shine * 0.2f, 0, 1) * 255);
      plasma_pal[i][3] = 255;
   }
   upload(TX_PLASMA, 64, 64, plasma_img, GL_LINEAR);
}

static void
update_plasma(void)
{
   static unsigned char row_a[64], col_b[64];
   const float t = T;
   int x, y;

   for (x = 0; x < 64; x++)
      row_a[x] = (unsigned char)(64 + 63 * ssin(x * 0.17f + t * 1.1f) + 32 * ssin(x * 0.07f - t * 0.6f));
   for (y = 0; y < 64; y++)
      col_b[y] = (unsigned char)(64 + 63 * ssin(y * 0.13f - t * 0.9f));
   for (y = 0; y < 64; y++) {
      const int d = (int)(40 * ssin(y * 0.09f + t * 0.7f));
      unsigned char *o = plasma_img + y * 64 * 4;

      for (x = 0; x < 64; x++, o += 4) {
         const unsigned char *c = plasma_pal[(row_a[x] + col_b[y] + (unsigned char)((x + y) * 3 + d) + (int)(t * 40)) & 255];

         o[0] = c[0];
         o[1] = c[1];
         o[2] = c[2];
         o[3] = 255;
      }
   }
   flush();
   gl_BindTexture(GL_TEXTURE_2D, tex[TX_PLASMA]);
   gl_TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, plasma_img);
   cur_tex = -2;                        /* bound behind the batch's back */
}

/* ------------------------------------------------------------------ the tribute */

static void
draw_tribute(float t_in)
{
   static const char *const lines[] = { "A TRIBUTE TO", "SUN MICROSYSTEMS", "AND", "COMMODORE-AMIGA" };
   const float w0[4] = { 1, 1, 1, 0.45f * fade }, w1[4] = { 1, 1, 1, 0.25f * fade };
   int i;

   update_plasma();
   use(TX_PLASMA, BL_ALPHA);
   rect(0, 0, VW, 380, w0, w1, 0.5f / 64, 0.5f / 64, 63.5f / 64, 63.5f / 64);
   draw_copper_lines(28);
   /* the Sun logo when it is there, turning slowly; else the letters */
   if (have_tex[TX_SUN]) {
      const float turn = scos(T * 0.9f), s = 150, x = VW * 0.25f, y = 200;
      const float u1 = (float)img_w[TX_SUN] / tex_w[TX_SUN], v1 = (float)img_h[TX_SUN] / tex_h[TX_SUN];
      const float w = s * (float)img_w[TX_SUN] / img_h[TX_SUN] * fabsf(turn);
      const float c[4] = { 1, 1, 1, fade };

      use(TX_SPRITES, BL_ADD);
      sprite(SP_GLOW, x, y, s * 2.2f, 0, 0.7f, 0.7f, 0.9f, 0.7f * fade);
      use(TX_SUN, BL_ALPHA);
      if (turn >= 0)
         rect(x - w / 2, y - s / 2, x + w / 2, y + s / 2, c, c, 0, 0, u1, v1);
      else
         rect(x - w / 2, y - s / 2, x + w / 2, y + s / 2, c, c, u1, 0, 0, v1);
   }
   for (i = 0; i < 4; i++) {
      /* each line types itself out after the one before */
      const char *s = lines[i];
      char buf[32];
      const int n = (int)clampf((t_in - i * 1.2f) * 14, 0, (float)strlen(s));
      const float size = (i & 1) ? 26 : 18;
      const float x = have_tex[TX_SUN] ? VW * 0.47f : (VW - text_width(s, size)) / 2;
      const float y = 110 + i * 46;
      const float g = 0.5f + 0.5f * ssin(T * 2 + i);
      const float top[4] = { 1, 1, 0.85f, fade }, bot[4] = { (i & 1) ? 0.95f : 0.6f, 0.55f + 0.3f * g, 0.2f, fade };

      memcpy(buf, s, (size_t)n);
      buf[n] = 0;
      text(buf, x, y, size, top, bot);
   }
}

/* ------------------------------------------------------------------ the scroller */

static const char scroll_text[] =
   "MERRY CHRISTMAS AND A HAPPY NEW YEAR FROM AMIX ON THE AMIGA 3000 ***  "
   "SEASON'S GREETINGS TO AMIX, TO EVERY AMIGA, TO SUN MICROSYSTEMS, TO OPENINDIANA, "
   "TO THE A3000 AND TO THE Z3660 ***  "
   "THE PICTURE IS DRAWN BY THE SECOND ARM CORE OF THE Z3660, THE 68060 MOVES THE SNOW AND MIXES THE MUSIC ***  "
   "JINGLE BELLS AND DECK THE HALLS, ARRANGED FOR AMIX ***  "
   "FROHE WEIHNACHTEN * FELIZ NAVIDAD * BUON NATALE * JOYEUX NOEL * GOD JUL ***  "
   "PRESS ESC OR CLICK TO LEAVE ...          ";

static void
draw_scroller(float base, float size)
{
   const float adv = size * 0.75f, total = (float)(sizeof(scroll_text) - 1) * adv;
   const float off = fract(T * 110 / total) * total;
   int i;

   for (i = 0; i < (int)(sizeof(scroll_text) - 1); i++) {
      float x = VW + i * adv - off;

      if (x < -adv)
         x += total;
      if (x < -adv || x > VW)
         continue;
      {
         const float y = base + 16 * ssin(x * 0.012f + T * 2.2f);
         const float hue = x * 0.006f + T * 0.8f;
         const float top[4] = { 1, 1, 0.9f, 1 };
         const float bot[4] = { 0.55f + 0.45f * ssin(hue), 0.55f + 0.45f * ssin(hue + 2.1f), 0.30f + 0.3f * ssin(hue + 4.2f), 1 };

         letter(scroll_text[i], x, y, size, top, bot);
      }
   }
}

/* ------------------------------------------------------------------ the frame */

#define LOOP 60.0f
#define FADE_T 1.5f

static void
scene(int n, float t_in)
{
   switch (n) {
   case 0:                              /* AMIX */
      draw_copper(200, 70);
      draw_banner(VW / 2, 205, 260);
      draw_title("MERRY CHRISTMAS", 52, 34);
      break;
   case 1:                              /* the tree */
      draw_tree(VW / 2, 222, 520);
      {
         static const char *const wish[] = { "FROHE WEIHNACHTEN", "FELIZ NAVIDAD", "SEASON'S GREETINGS" };
         const char *s = wish[(int)(t_in / 6) % 3];
         const float top[4] = { 1, 1, 1, fade }, bot[4] = { 0.6f, 0.85f, 1, fade };

         text_centred(s, 28, 26, top, bot);
      }
      break;
   case 2:                              /* the tribute */
      draw_tribute(t_in);
      break;
   }
}

static void
draw_frame(void)
{
   static const float starts[4] = { 0, 21, 41, LOOP };
   const float lt = fract(T / LOOP) * LOOP;
   int s;

   gl_Clear(GL_COLOR_BUFFER_BIT);
   draw_sky();
   draw_stars();
   draw_moon();
   draw_snow(0);
   draw_hills(0);
   /* the scenes, each fading in over the last FADE_T before its start
      while the one before fades out; scene 0 comes back at the loop's end */
   for (s = 0; s < 3; s++) {
      float f, t_in = lt - starts[s];

      if (s == 0 && lt >= LOOP - FADE_T) {
         f = smooth(LOOP - FADE_T, LOOP, lt);
         t_in = lt - LOOP;
      } else if (s == 0) {
         f = 1 - smooth(starts[1] - FADE_T, starts[1], lt);
      } else {
         f = smooth(starts[s] - FADE_T, starts[s], lt) * (1 - smooth(starts[s + 1] - FADE_T, starts[s + 1], lt));
      }
      fade = f;
      if (fade > 0.01f)
         scene(s, t_in);
   }
   fade = 1;
   draw_snow(1);
   draw_hills(1);
   draw_copper_lines(386);
   draw_scroller(412, 34);
   draw_snow(2);
   /* from black at the start */
   if (T < 2) {
      const float k[4] = { 0, 0, 0, 1 - T / 2 };

      use(TX_NONE, BL_ALPHA);
      rect(0, 0, VW, VH, k, k, 0, 0, 0, 0);
   }
   flush();
   zzgl_swap();
   zzgl_platform_frame();
}

static void
init_gl(void)
{
   VW = VH * W / H;
   init_sine();
   gl_Viewport(0, 0, W, H);
   gl_ClearColor(0, 0, 0, 1);
   gl_ShadeModel(GL_SMOOTH);
   gl_Disable(GL_DEPTH_TEST);
   gl_Disable(GL_CULL_FACE);
   gl_Disable(GL_LIGHTING);
   gl_MatrixMode(GL_PROJECTION);
   gl_LoadIdentity();
   gl_Ortho(0, VW, VH, 0, -1, 1);
   gl_MatrixMode(GL_MODELVIEW);
   gl_LoadIdentity();
   gl_TexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
   gl_EnableClientState(GL_VERTEX_ARRAY);
   gl_EnableClientState(GL_COLOR_ARRAY);
   make_font();
   make_sprites();
   make_plasma();
   if (load_tga(TX_AMIX, "amix.tga") < 0)
      fprintf(stderr, "xmas: no amix.tga, the AMIX title in letters\n");
   load_tga(TX_SUN, "logos/sun.tga");   /* optional, local */
   cur_tex = -1;
   want_tex = TX_NONE;
   want_blend = BL_OFF;
}

static int
load_gl(void)
{
#define X(ret, name, args) \
   if (!(gl_##name = (ret (*) args)zzgl_GetProcAddress("gl" #name))) { \
      fprintf(stderr, "xmas: no gl%s\n", #name); \
      return -1; \
   }
   GL_FUNCS(X)
#undef X
   return 0;
}

#ifdef XMAS_HOST
/* the PC: render the moments XMAS_SHOTS names (seconds, comma separated) */
extern void xmas_host_shot(int n);

int
main(void)
{
   const char *e = getenv("XMAS_SHOTS");
   char *list, *p;
   int n = 0;

   if ((e = getenv("XMAS_W")))
      W = atoi(e);
   if ((e = getenv("XMAS_H")))
      H = atoi(e);
   if (zzgl_platform_open(NULL, 0, 0, 0, W, H) != 0 || load_gl() < 0)
      return 1;
   init_gl();
   list = strdup(getenv("XMAS_SHOTS") ? getenv("XMAS_SHOTS") : "5,30,50");
   for (p = strtok(list, ","); p; p = strtok(NULL, ","), n++) {
      T = (float)atof(p);
      draw_frame();
      xmas_host_shot(n);
   }
   zzgl_platform_close();
   return 0;
}

#else /* AMIX */

static Display *dpy;
static Window win;
static int win_x, win_y;
static MODULE *module;
static Atom wm_delete;
static volatile sig_atomic_t stop_sig;
static int cleaned, music_on;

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
   if (load_gl() < 0)
      return 1;
   init_gl();
   start_music(argc > 1 ? argv[1] : "xmas.mod");
   t0 = now();
   while (!stop_sig) {
      const float t = now();

      T = start + t - t0;
      if (events(t))
         break;
      if (module)
         MikMod_Update();
      draw_frame();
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
