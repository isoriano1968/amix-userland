/*
 * xmas_host.c -- the Christmas demo on the PC, for pictures before the
 * board: xmas.c built with -DXMAS_HOST computes each moment with amix-gate's
 * xmasfx.c, the very code core 1 runs, and this writes the frame as
 * XMAS_OUT<n>.ppm (default xmas-<n>.ppm).  make host-shots builds and runs
 * it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

/* the frame (RGBA, bottom row first) as PPM, top row first; XMAS_565=1
   first reduces it to 5-6-5 as the Z3660's HDMI shows it */
void
xmas_host_shot(const uint32_t *fb, int w, int h, int n)
{
   const char *pre = getenv("XMAS_OUT") ? getenv("XMAS_OUT") : "xmas-";
   const int r565 = getenv("XMAS_565") != NULL;
   char name[512];
   FILE *f;
   int x, y, c;

   snprintf(name, sizeof(name), "%s%d.ppm", pre, n);
   if (!(f = fopen(name, "wb"))) {
      perror(name);
      exit(1);
   }
   fprintf(f, "P6\n%d %d\n255\n", w, h);
   for (y = h - 1; y >= 0; y--)
      for (x = 0; x < w; x++) {
         const uint32_t p = fb[(size_t)y * w + x];

         for (c = 0; c < 3; c++) {
            const int bits = c == 1 ? 6 : 5, v8 = (int)(p >> (8 * c) & 255), v = v8 >> (8 - bits);

            fputc(r565 ? (v << (8 - bits)) | (v >> (2 * bits - 8)) : v8, f);
         }
      }
   fclose(f);
   fprintf(stderr, "xmas-host: %s\n", name);
}
