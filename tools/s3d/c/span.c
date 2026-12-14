/*
 * the span of the model's frequencies: s3dm_hz of its first and last
 * points, the ends of the panel's frequency graph
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "s3dmodel.h"
#include <stdio.h>
int main(void) {
  printf("%u Hz to %u Hz\n", s3dm_hz(0), s3dm_hz(S3DM_N - 1));
  return 0;
}
