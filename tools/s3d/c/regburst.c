/*
 * regburst: reads mixer registers as fast as the register hwdep allows and
 * logs each change with its time; -p first pulses 50h bit 2 low for 1 ms,
 * -w REG=VAL first writes a register
 * usage: regburst [-p] [-w REG=VAL] MS REG [REG...]
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

struct es1869_reg {
  uint8_t bank, ldn, reg, flags, value, pad[3];
};
#define RD _IOWR('H', 0x62, struct es1869_reg)
#define WR _IOW('H', 0x63, struct es1869_reg)

static long long now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static int rd(int fd, int reg) {
  struct es1869_reg r;
  memset(&r, 0, sizeof(r));
  r.reg = reg;
  if (ioctl(fd, RD, &r) < 0)
    return -1;
  return r.value;
}

static int wr(int fd, int reg, int v) {
  struct es1869_reg r;
  memset(&r, 0, sizeof(r));
  r.reg = reg;
  r.value = v;
  return ioctl(fd, WR, &r);
}

int main(int argc, char **argv) {
  int a = 1, pulse = 0, n = 0, regs[16], last[16], fd, i, v, wreg = -1,
      wval = 0;
  long long t0, end, reads = 0;
  if (argc > a && !strcmp(argv[a], "-p"))
    pulse = 1, a++;
  if (argc > a + 1 && !strcmp(argv[a], "-w")) {
    char *eq = strchr(argv[a + 1], '=');
    if (!eq)
      return 2;
    wreg = strtol(argv[a + 1], NULL, 16);
    wval = strtol(eq + 1, NULL, 16);
    a += 2;
  }
  if (argc < a + 2)
    return 2;
  end = atoll(argv[a++]) * 1000000LL;
  for (; a < argc && n < 16; a++)
    regs[n++] = strtol(argv[a], NULL, 16);
  fd = open("/dev/snd/hwC0D2", O_RDWR);
  if (fd < 0)
    fd = open("/dev/snd/hwC0D2", O_RDONLY);
  if (fd < 0)
    return 1;
  for (i = 0; i < n; i++)
    last[i] = -2;
  t0 = now();
  if (pulse) {
    int old = rd(fd, 0x50);
    wr(fd, 0x50, old & ~4);
    while (now() - t0 < 1000000)
      ;
    wr(fd, 0x50, old);
    printf("pulse %02X\n", old);
  }
  if (wreg >= 0) {
    long long tw = now();
    int err = wr(fd, wreg, wval);
    printf("write %02X=%02X %s at %lld\n", wreg, wval, err ? "FAILED" : "ok",
           tw - t0);
  }
  end += t0;
  while (now() < end) {
    for (i = 0; i < n; i++) {
      v = rd(fd, regs[i]);
      reads++;
      if (v != last[i]) {
        printf("%lld %02X %02X\n", now() - t0, regs[i], v);
        last[i] = v;
      }
    }
  }
  printf("reads %lld in %lld ns\n", reads, now() - t0);
  return 0;
}
