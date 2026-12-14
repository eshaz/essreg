/*
 * the graph's model, timed on the host for each view and setting
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "graph.h"
#include "s3dmodel.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

int main(void) {
  static struct gr_data d;
  u8 reg[S3DM_REGS] = {0x0D, 0x3F, 0x60, 0x90, 0x94, 0x08};
  int view, k, n = 200;
  double t0, t;
  const char *names[] = {"freq", "limit", "time"};
  int views[] = {GR_FREQ, GR_LIMIT, GR_TIME};

  for (k = 0; k < 3; k++) {
    view = views[k];
    t0 = now();
    for (int i = 0; i < n; i++) {
      reg[1] = (u8)(i & 63);
      gr_need(&d, reg, view);
    }
    t = (now() - t0) / n;
    printf("%-5s limit on : %8.1f us a model\n", names[k], t * 1e6);
    reg[0] = 0x0C;
    t0 = now();
    for (int i = 0; i < n; i++) {
      reg[1] = (u8)(i & 63);
      gr_need(&d, reg, view);
    }
    t = (now() - t0) / n;
    printf("%-5s limit off: %8.1f us a model\n", names[k], t * 1e6);
    reg[0] = 0x0D;
  }
  return 0;
}
