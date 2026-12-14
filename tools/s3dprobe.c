/*
 * s3dprobe runs a list of reads and writes of the ES1869's mixer
 * registers through the driver's register hwdep, back to back, and logs
 * each answer with its time: the register queries of the 3-D effect's
 * oracle, which tools/s3doracle.py writes and checks.
 *
 * Usage:
 *   `s3dprobe [-k CARD] [-o LOG] [-n] QUERY`
 *
 * Notes:
 *
 * A query line is one operation, with registers and values in hex:
 *   `w 54 8F`               write a register
 *   `r 5E [N]`              read it N times (once by default)
 *   `d 50-5F,D0-DF`         read each register of the ranges once
 *   `t 5E[,5C] US [GAP]`    read them in turn for US microseconds, each
 *                           round of reads GAP microseconds at least after
 *                           the last (0 by default), and log each change
 *   `e 5E FF US`            wait until the register's bits in the mask
 *                           change, for US microseconds at most
 *   `s US`                  wait
 *   `m TEXT`                a marker
 * Each operation logs a line with the microseconds since the start: W, R,
 * D (the first register and the values), C (a trace's change) and E (its
 * end, with its reads and their longest gap), Y (a wait's end, or a
 * timeout's T) and M. -n refuses writes. Mixer 50h to 5Fh are read at the
 * start, and those the query writes are written back at the end, also
 * after a signal, in the order of their first writes, with 50h last.
 * 40h is never read, because a read moves its sequence on. Writes need
 * the driver's regs_write parameter and root. A trace's reads go back to
 * back unless GAP spaces them: on the Armada, reads back to back for
 * 100 ms at a time starve the card's ISA DMA, and a take running then
 * fails with an xrun.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

// the register hwdep, as the driver's linux/es1869/uapi/es1869.h has it
struct es1869_reg {
  uint8_t bank;
  uint8_t ldn;
  uint8_t reg;
  uint8_t flags;
  uint8_t value;
  uint8_t pad[3];
};
#define ES1869_IOCTL_READ _IOWR('H', 0x62, struct es1869_reg)
#define ES1869_IOCTL_WRITE _IOW('H', 0x63, struct es1869_reg)
#define ES1869_HWDEP_REGS 2 // hwdep 2, "ES1869 regs"

enum { OP_W, OP_R, OP_D, OP_T, OP_E, OP_S, OP_M };

struct op {
  int kind;
  int reg, value; // W; R and E keep their count or mask in value
  long us;        // T, E and S
  long gap;       // T: microseconds from one round of reads to the next
  int nregs;      // D and T
  uint8_t *regs;
  char *text; // M
};

static int hw_fd = -1;
static FILE *out;
static struct timespec t0;
static volatile sig_atomic_t stop;
static int start_val[256];
static int order[256], nwritten;
static uint8_t written[256];

static void die(const char *fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  fputs("s3dprobe: ", stderr);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
  va_end(ap);
  exit(1);
}

static long long now_us(void) {
  struct timespec t;

  clock_gettime(CLOCK_MONOTONIC, &t);
  return (t.tv_sec - t0.tv_sec) * 1000000LL + (t.tv_nsec - t0.tv_nsec) / 1000;
}

static int reg_io(int write, int reg, int *value) {
  struct es1869_reg r;

  if (reg == 0x40)
    return -EPERM;
  memset(&r, 0, sizeof(r));
  r.bank = 0; // mixer, Audio_Base+4/+5
  r.reg = (uint8_t)reg;
  r.value = (uint8_t)*value;
  if (ioctl(hw_fd, write ? ES1869_IOCTL_WRITE : ES1869_IOCTL_READ, &r) < 0)
    return -errno;
  *value = r.value;
  return 0;
}

static int rd(int reg) {
  int v = 0, err = reg_io(0, reg, &v);

  if (err < 0) {
    fprintf(out, "X %lld read %02X %s\n", now_us(), reg, strerror(-err));
    stop = 1;
    return -1;
  }
  return v;
}

static void on_signal(int sig) {
  (void)sig;
  stop = 1;
}

static int hex(const char *s, int max) {
  char *end;
  long v = strtol(s, &end, 16);

  if (!*s || *end || v < 0 || v > max)
    return -1;
  return (int)v;
}

// "50-5F,D0-DF" or "5E,5C": the registers in the order given
static int parse_regs(char *s, uint8_t **regs) {
  uint8_t *list = malloc(256 * 4);
  int n = 0;
  char *part, *save = 0;

  if (!list)
    die("out of memory");
  for (part = strtok_r(s, ",", &save); part; part = strtok_r(0, ",", &save)) {
    char *dash = strchr(part, '-');
    int a, b;

    if (dash)
      *dash = 0;
    a = hex(part, 255);
    b = dash ? hex(dash + 1, 255) : a;
    if (a < 0 || b < a || n + (b - a + 1) > 256 * 4)
      return -1;
    for (; a <= b; a++)
      list[n++] = (uint8_t)a;
  }
  *regs = list;
  return n;
}

static struct op *read_query(const char *path, int *nops, int no_writes) {
  FILE *f = fopen(path, "r");
  struct op *ops = 0;
  int n = 0, cap = 0, line = 0;
  char buf[512];

  if (!f)
    die("can't read %s", path);
  while (fgets(buf, sizeof(buf), f)) {
    char *k, *a, *b, *save = 0;
    struct op o;

    line++;
    buf[strcspn(buf, "\r\n")] = 0;
    k = strtok_r(buf, " \t", &save);
    if (!k || *k == '#')
      continue;
    memset(&o, 0, sizeof(o));
    if (*k == 'm') {
      o.kind = OP_M;
      a = strtok_r(0, "", &save);
      o.text = strdup(a ? a : "");
    } else {
      a = strtok_r(0, " \t", &save);
      b = strtok_r(0, " \t", &save);
      switch (*k) {
      case 'w':
        o.kind = OP_W;
        o.reg = a ? hex(a, 255) : -1;
        o.value = b ? hex(b, 255) : -1;
        if (o.value < 0)
          o.reg = -1;
        if (no_writes)
          die("line %d: a write, with -n", line);
        break;
      case 'r':
        o.kind = OP_R;
        o.reg = a ? hex(a, 255) : -1;
        o.value = b ? atoi(b) : 1;
        if (o.value < 1)
          o.reg = -1;
        break;
      case 'd':
      case 't':
        o.kind = *k == 'd' ? OP_D : OP_T;
        o.nregs = a ? parse_regs(a, &o.regs) : -1;
        o.reg = o.nregs > 0 ? 0 : -1;
        if (o.kind == OP_T)
          o.us = b ? atol(b) : 0;
        if (o.kind == OP_T) {
          a = strtok_r(0, " \t", &save);
          o.gap = a ? atol(a) : 0;
        }
        if (o.kind == OP_T && o.us <= 0)
          o.reg = -1;
        break;
      case 'e':
        o.kind = OP_E;
        o.reg = a ? hex(a, 255) : -1;
        o.value = b ? hex(b, 255) : -1;
        a = strtok_r(0, " \t", &save);
        o.us = a ? atol(a) : 0;
        if (o.value <= 0 || o.us <= 0)
          o.reg = -1;
        break;
      case 's':
        o.kind = OP_S;
        o.us = a ? atol(a) : -1;
        o.reg = o.us >= 0 ? 0 : -1;
        break;
      default:
        o.reg = -1;
      }
      if (o.reg < 0 || o.reg == 0x40)
        die("line %d of %s: bad operation", line, path);
      if (o.kind == OP_D || o.kind == OP_T)
        for (int i = 0; i < o.nregs; i++)
          if (o.regs[i] == 0x40)
            die("line %d of %s: 40h is never read", line, path);
    }
    if (n == cap) {
      cap = cap ? cap * 2 : 1024;
      ops = realloc(ops, cap * sizeof(*ops));
      if (!ops)
        die("out of memory");
    }
    ops[n++] = o;
  }
  fclose(f);
  *nops = n;
  return ops;
}

static void dump(const uint8_t *regs, int n) {
  long long t = now_us();
  int i, run = 0;

  // one D line for each run of consecutive registers
  for (i = 0; i < n && !stop; i++) {
    int v = rd(regs[i]);

    if (v < 0)
      return;
    if (!run || regs[i] != regs[i - 1] + 1) {
      if (run)
        fputc('\n', out);
      fprintf(out, "D %lld %02X ", t, regs[i]);
    }
    fprintf(out, "%02X", v);
    run = 1;
  }
  if (run)
    fputc('\n', out);
}

static void trace(const uint8_t *regs, int n, long us, long every) {
  int last[256 * 4], i;
  long long start = now_us(), prev = start, gap = 0, t, reads = 0;

  long long round = start;

  for (i = 0; i < n; i++)
    last[i] = -1;
  for (;;) {
    // a round of reads no sooner than GAP after the last one
    while (every && now_us() - round < every)
      ;
    round = now_us();
    for (i = 0; i < n; i++) {
      int v = rd(regs[i]);

      if (v < 0)
        return;
      t = now_us();
      reads++;
      if (t - prev > gap)
        gap = t - prev;
      prev = t;
      if (v != last[i]) {
        fprintf(out, "C %lld %02X %02X\n", t, regs[i], v);
        last[i] = v;
      }
    }
    if (prev - start >= us || stop)
      break;
  }
  for (i = 0; i < n; i++)
    fprintf(out, "E %lld %02X %lld %lld\n", prev, regs[i], reads / n, gap);
}

static void wait_change(int reg, int mask, long us) {
  long long start = now_us(), t;
  int first = rd(reg), v;

  if (first < 0)
    return;
  do {
    v = rd(reg);
    if (v < 0)
      return;
    t = now_us();
    if ((v ^ first) & mask) {
      fprintf(out, "Y %lld %02X %02X %02X\n", t, reg, first, v);
      return;
    }
  } while (t - start < us && !stop);
  fprintf(out, "T %lld %02X %02X\n", t, reg, v);
}

static void restore(void) {
  int i;

  // in the order of the first writes, with 50h, the switch, last
  for (i = 0; i <= nwritten; i++) {
    int reg = i < nwritten ? order[i] : 0x50, v;

    if ((i < nwritten && reg == 0x50) || !written[reg] || start_val[reg] < 0)
      continue;
    v = start_val[reg];
    if (reg_io(1, reg, &v) < 0)
      fprintf(out, "X %lld restore %02X failed\n", now_us(), reg);
    else
      fprintf(out, "W %lld %02X %02X restore\n", now_us(), reg, start_val[reg]);
  }
}

static void usage(void) {
  fputs("usage: s3dprobe [-k CARD] [-o LOG] [-n] QUERY\n", stderr);
  exit(2);
}

int main(int argc, char **argv) {
  const char *card = "ES1869", *log = 0;
  char name[96], link[64];
  struct op *ops;
  int opt, nops, i, no_writes = 0;
  ssize_t len;
  struct sigaction sa;

  while ((opt = getopt(argc, argv, "k:o:n")) != -1) {
    switch (opt) {
    case 'k':
      card = optarg;
      break;
    case 'o':
      log = optarg;
      break;
    case 'n':
      no_writes = 1;
      break;
    default:
      usage();
    }
  }
  if (optind != argc - 1)
    usage();
  ops = read_query(argv[optind], &nops, no_writes);

  // the card's number, from /proc/asound/ES1869 -> card0
  snprintf(name, sizeof(name), "/proc/asound/%s", card);
  len = readlink(name, link, sizeof(link) - 1);
  if (len <= 4 || strncmp(link, "card", 4))
    die("no card %s", card);
  link[len] = 0;
  snprintf(name, sizeof(name), "/dev/snd/hwC%sD%d", link + 4,
           ES1869_HWDEP_REGS);
  hw_fd = open(name, no_writes ? O_RDONLY : O_RDWR);
  if (hw_fd < 0)
    die("can't open %s: %s", name, strerror(errno));
  out = log ? fopen(log, "w") : stdout;
  if (!out)
    die("can't write %s", log);
  setvbuf(out, 0, _IOFBF, 1 << 20);

  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_signal;
  sigaction(SIGINT, &sa, 0);
  sigaction(SIGTERM, &sa, 0);
  sigaction(SIGHUP, &sa, 0);
  clock_gettime(CLOCK_MONOTONIC, &t0);
  fprintf(out, "H %s %s %d ops, monotonic %lld.%09ld\n", argv[optind], name,
          nops, (long long)t0.tv_sec, t0.tv_nsec);
  for (i = 0; i < 256; i++)
    start_val[i] = -1;
  for (i = 0x50; i <= 0x5F; i++)
    start_val[i] = rd(i);
  if (stop)
    die("can't read the registers");
  {
    uint8_t all[16];

    for (i = 0; i < 16; i++)
      all[i] = (uint8_t)(0x50 + i);
    dump(all, 16);
  }

  for (i = 0; i < nops && !stop; i++) {
    struct op *o = &ops[i];
    int v, k;

    switch (o->kind) {
    case OP_W:
      if (start_val[o->reg] < 0)
        start_val[o->reg] = rd(o->reg);
      if (!written[o->reg]) {
        written[o->reg] = 1;
        order[nwritten++] = o->reg;
      }
      v = o->value;
      k = reg_io(1, o->reg, &v);
      if (k < 0) {
        fprintf(out, "X %lld write %02X %s\n", now_us(), o->reg, strerror(-k));
        stop = 1;
      } else {
        fprintf(out, "W %lld %02X %02X\n", now_us(), o->reg, o->value);
      }
      break;
    case OP_R:
      for (k = 0; k < o->value && !stop; k++) {
        v = rd(o->reg);
        if (v >= 0)
          fprintf(out, "R %lld %02X %02X\n", now_us(), o->reg, v);
      }
      break;
    case OP_D:
      dump(o->regs, o->nregs);
      break;
    case OP_T:
      trace(o->regs, o->nregs, o->us, o->gap);
      break;
    case OP_E:
      wait_change(o->reg, o->value, o->us);
      break;
    case OP_S:
      if (o->us)
        usleep(o->us);
      break;
    case OP_M:
      fprintf(out, "M %lld %s\n", now_us(), o->text);
      break;
    }
  }
  if (stop && i < nops)
    fprintf(out, "X %lld stopped before operation %d\n", now_us(), i + 1);
  restore();
  fprintf(out, "Z %lld\n", now_us());
  fclose(out);
  return stop && i < nops ? 1 : 0;
}
