/*
 * s3drun plays a test vector and records it at the same time, for the
 * measurements of the ES1869's 3-D effect on Linux. At given frames of
 * the vector it writes ALSA controls, the chip's registers through the
 * driver's register hwdep, or a sysfs parameter, and its log says when
 * each write happened against both streams' clocks. It can also read
 * mixer registers over and over and log each change.
 *
 * Usage:
 *   `s3drun -p PLAY -c CAP -i VECTOR.wav -o TAKE.wav [-C CAP2 -O TAKE2.wav]
 *    [-s SCHEDULE] [-l LOG] [-k CARD] [-t TAIL_MS] [-f PERIOD] [-n PERIODS]
 *    [-w REGS[@MS]]...`
 *
 * Notes:
 *
 * A schedule line is a frame of the vector and an action:
 *   `FRAME ctl MIXER:3D Control - Level=63`  (CARD: for the card's controls)
 *   `FRAME reg 52=3F`                        (a mixer register, in hex)
 *   `FRAME pulse 1000`                       (50h bit 2 low for 1000 us)
 *   `FRAME sysfs /sys/module/snd_es1869/parameters/spatial_switch=1`
 *   `FRAME mark TEXT`
 * An action runs once the vector's playing frame reaches FRAME. Register
 * writes need the driver's regs_write parameter and root. Playback and
 * capture on one card start together through snd_pcm_link; on two cards
 * the capture starts first. The log's S lines give each stream's frame at
 * a CLOCK_MONOTONIC time, and the A lines each action's time, so that the
 * analysis maps an action onto the recording. A take with an xrun fails.
 *
 * -w reads the mixer registers REGS, such as 50-5F,7A, every MS
 * milliseconds (100 by default), up to four sets, and a w line logs each
 * value that differs from the set's last read, all of them the first
 * time. 40h is never read, because a read moves its sequence on.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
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

#define MAX_ACTIONS 4096
#define LOG_SIZE (4 << 20)
#define STATUS_NS 10000000LL // a status line per stream every 10 ms

enum { A_CTL, A_REG, A_PULSE, A_SYSFS, A_MARK };

struct action {
  long long frame;
  int kind;
  int reg, value;            // A_REG; A_PULSE keeps its microseconds in value
  char text[200];            // A_SYSFS path=value, A_MARK text, A_CTL spec
  snd_ctl_elem_value_t *ctl; // A_CTL, resolved before the take
};

struct stream {
  const char *dev, *path;
  snd_pcm_t *pcm;
  snd_pcm_format_t fmt;
  int bytes; // per sample
  int chans;
  long long frames; // written or read
  FILE *out;        // capture
  long long data_bytes;
  long long next_status;
  char tag;
};

static struct action acts[MAX_ACTIONS];
static int n_acts;
static char *logbuf;
static size_t log_len;
static snd_ctl_t *ctl;
static int hw_fd = -1;
static unsigned rate;

#define MAX_WATCH 4

// mixer registers read over and over, each change logged
struct watch {
  uint8_t reg[256], last[256];
  int n, have;
  long long period_ns, next;
};

static struct watch watches[MAX_WATCH];
static int n_watch;

static void die(const char *fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  fprintf(stderr, "s3drun: ");
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fputc('\n', stderr);
  exit(1);
}

static long long now_ns(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

// appends a line to the log, which is written only after the take
static void logf_(const char *fmt, ...) {
  va_list ap;
  int n;

  if (log_len + 512 > LOG_SIZE)
    return;
  va_start(ap, fmt);
  n = vsnprintf(logbuf + log_len, LOG_SIZE - log_len, fmt, ap);
  va_end(ap);
  if (n > 0)
    log_len += n;
}

static uint32_t rd32(const uint8_t *p) {
  return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v) {
  p[0] = v;
  p[1] = v >> 8;
  p[2] = v >> 16;
  p[3] = v >> 24;
}

// reads a PCM WAV whole: 16 or 24 bits
static uint8_t *read_wav(const char *path, int *chans, int *bytes,
                         unsigned *wrate, long long *frames) {
  FILE *f = fopen(path, "rb");
  uint8_t hdr[12], ck[8], fmt[16];
  uint8_t *data = NULL;
  int have_fmt = 0;

  if (!f)
    die("can't open %s", path);
  if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) ||
      memcmp(hdr + 8, "WAVE", 4))
    die("%s isn't a WAV file", path);
  while (fread(ck, 1, 8, f) == 8) {
    uint32_t len = rd32(ck + 4);

    if (!memcmp(ck, "fmt ", 4) && len >= 16) {
      if (fread(fmt, 1, 16, f) != 16)
        die("%s: short fmt chunk", path);
      fseek(f, len - 16 + (len & 1), SEEK_CUR);
      if (fmt[0] != 1 && fmt[0] != 0xfe)
        die("%s isn't PCM", path);
      *chans = fmt[2];
      *wrate = rd32(fmt + 4);
      *bytes = fmt[14] / 8;
      have_fmt = 1;
    } else if (!memcmp(ck, "data", 4) && have_fmt) {
      data = malloc(len ? len : 1);
      if (!data || fread(data, 1, len, f) != len)
        die("%s: short data", path);
      *frames = len / (*chans * *bytes);
      break;
    } else {
      fseek(f, len + (len & 1), SEEK_CUR);
    }
  }
  fclose(f);
  if (!data)
    die("%s has no data", path);
  if (*bytes != 2 && *bytes != 3)
    die("%s: %d-bit samples, want 16 or 24", path, *bytes * 8);
  return data;
}

static void wav_header(uint8_t *h, int chans, int bytes, long long data) {
  memcpy(h, "RIFF", 4);
  wr32(h + 4, (uint32_t)(36 + data));
  memcpy(h + 8, "WAVEfmt ", 8);
  wr32(h + 16, 16);
  h[20] = 1;
  h[21] = 0;
  h[22] = chans;
  h[23] = 0;
  wr32(h + 24, rate);
  wr32(h + 28, rate * chans * bytes);
  h[32] = chans * bytes;
  h[33] = 0;
  h[34] = bytes * 8;
  h[35] = 0;
  memcpy(h + 36, "data", 4);
  wr32(h + 40, (uint32_t)data);
}

static void open_pcm(struct stream *s, snd_pcm_stream_t dir,
                     snd_pcm_format_t want, int chans, snd_pcm_uframes_t period,
                     unsigned periods) {
  snd_pcm_hw_params_t *hw;
  snd_pcm_sw_params_t *sw;
  snd_pcm_uframes_t buf;
  unsigned r = rate;
  int err;

  err = snd_pcm_open(&s->pcm, s->dev, dir, SND_PCM_NONBLOCK);
  if (err < 0)
    die("%s: %s", s->dev, snd_strerror(err));
  snd_pcm_hw_params_alloca(&hw);
  snd_pcm_hw_params_any(s->pcm, hw);
  snd_pcm_hw_params_set_rate_resample(s->pcm, hw, 0);
  if (snd_pcm_hw_params_set_access(s->pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED) <
      0)
    die("%s: no interleaved access", s->dev);
  s->fmt = want;
  if (snd_pcm_hw_params_set_format(s->pcm, hw, want) < 0) {
    if (dir == SND_PCM_STREAM_PLAYBACK)
      die("%s takes no %s", s->dev, snd_pcm_format_name(want));
    s->fmt = SND_PCM_FORMAT_S16_LE;
    if (snd_pcm_hw_params_set_format(s->pcm, hw, s->fmt) < 0)
      die("%s takes neither S24_3LE nor S16_LE", s->dev);
  }
  s->bytes = s->fmt == SND_PCM_FORMAT_S16_LE ? 2 : 3;
  s->chans = chans;
  if (snd_pcm_hw_params_set_channels(s->pcm, hw, chans) < 0)
    die("%s takes no %d channels", s->dev, chans);
  if (snd_pcm_hw_params_set_rate(s->pcm, hw, r, 0) < 0)
    die("%s takes no %u Hz", s->dev, r);
  snd_pcm_hw_params_set_period_size_near(s->pcm, hw, &period, 0);
  buf = period * periods;
  snd_pcm_hw_params_set_buffer_size_near(s->pcm, hw, &buf);
  err = snd_pcm_hw_params(s->pcm, hw);
  if (err < 0)
    die("%s: hw_params: %s", s->dev, snd_strerror(err));
  snd_pcm_sw_params_alloca(&sw);
  snd_pcm_sw_params_current(s->pcm, sw);
  // the take starts the streams itself
  snd_pcm_sw_params_set_start_threshold(s->pcm, sw, (snd_pcm_uframes_t)-1 >> 1);
  snd_pcm_sw_params_set_tstamp_mode(s->pcm, sw, SND_PCM_TSTAMP_ENABLE);
  snd_pcm_sw_params_set_tstamp_type(s->pcm, sw, SND_PCM_TSTAMP_TYPE_MONOTONIC);
  err = snd_pcm_sw_params(s->pcm, sw);
  if (err < 0)
    die("%s: sw_params: %s", s->dev, snd_strerror(err));
  snd_pcm_hw_params_current(s->pcm, hw);
  snd_pcm_hw_params_get_period_size(hw, &period, 0);
  snd_pcm_hw_params_get_buffer_size(hw, &buf);
  logf_("D %c %s %s %u %lu %lu\n", s->tag, s->dev, snd_pcm_format_name(s->fmt),
        rate, (unsigned long)period, (unsigned long)buf);
}

// logs a stream's frame at the status's CLOCK_MONOTONIC time
static void status_line(struct stream *s) {
  snd_pcm_status_t *st;
  snd_htimestamp_t ts;
  long long t;

  snd_pcm_status_alloca(&st);
  if (snd_pcm_status(s->pcm, st) < 0)
    return;
  snd_pcm_status_get_htstamp(st, &ts);
  t = ts.tv_sec * 1000000000LL + ts.tv_nsec;
  if (s->tag == 'p')
    logf_("S p %lld %lld %ld\n", t, s->frames,
          (long)snd_pcm_status_get_delay(st));
  else
    logf_("S %c %lld %lld %ld\n", s->tag, t, s->frames,
          (long)snd_pcm_status_get_avail(st));
}

static int hw_reg(int write, int reg, int *value) {
  struct es1869_reg r;

  memset(&r, 0, sizeof(r));
  r.bank = 0; // mixer, Audio_Base+4/+5
  r.reg = reg;
  r.value = *value;
  if (ioctl(hw_fd, write ? ES1869_IOCTL_WRITE : ES1869_IOCTL_READ, &r) < 0)
    return -errno;
  *value = r.value;
  return 0;
}

static void reg_dump(const char *when) {
  int reg, v;

  if (hw_fd < 0)
    return;
  logf_("R %s", when);
  for (reg = 0x50; reg <= 0x5b; reg++) {
    v = 0;
    if (hw_reg(0, reg, &v) < 0)
      logf_(" %02X=??", reg);
    else
      logf_(" %02X=%02X", reg, v);
  }
  logf_("\n");
}

// a -w argument: hex registers and ranges, and @ the period in ms
static void add_watch(const char *spec) {
  struct watch *w;
  const char *p = spec;
  char *end;
  long lo, hi, r;

  if (n_watch >= MAX_WATCH)
    die("more than %d -w sets", MAX_WATCH);
  w = &watches[n_watch++];
  memset(w, 0, sizeof(*w));
  w->period_ns = 100000000LL;
  while (*p && *p != '@') {
    lo = hi = strtol(p, &end, 16);
    if (end == p)
      die("bad -w %s", spec);
    p = end;
    if (*p == '-') {
      hi = strtol(p + 1, &end, 16);
      if (end == p + 1)
        die("bad -w %s", spec);
      p = end;
    }
    if (lo < 0 || hi > 0xFF || lo > hi)
      die("bad -w %s", spec);
    for (r = lo; r <= hi; r++)
      if (r != 0x40 && w->n < 256)
        w->reg[w->n++] = (uint8_t)r;
    if (*p == ',')
      p++;
  }
  if (*p == '@')
    w->period_ns = (long long)(atof(p + 1) * 1e6);
  if (!w->n || w->period_ns <= 0)
    die("bad -w %s", spec);
}

static void watch_scan(struct watch *w) {
  int i, v;

  for (i = 0; i < w->n; i++) {
    v = 0;
    if (hw_reg(0, w->reg[i], &v) < 0) {
      if (!w->have)
        logf_("W watch %02X %s\n", w->reg[i], strerror(errno));
      continue;
    }
    if (!w->have || v != w->last[i]) {
      logf_("w %lld %02X %02X\n", now_ns(), w->reg[i], v);
      w->last[i] = (uint8_t)v;
    }
  }
  w->have = 1;
}

static snd_ctl_elem_value_t *resolve_ctl(const char *spec) {
  char name[160];
  const char *eq = strrchr(spec, '='), *colon = strchr(spec, ':');
  snd_ctl_elem_iface_t iface = SND_CTL_ELEM_IFACE_MIXER;
  snd_ctl_elem_id_t *id;
  snd_ctl_elem_info_t *info;
  snd_ctl_elem_value_t *val;
  long v[8];
  int nv = 0, i, count;
  const char *p;

  if (!eq || !colon || colon > eq)
    die("bad ctl action \"%s\"", spec);
  if (!strncmp(spec, "CARD:", 5))
    iface = SND_CTL_ELEM_IFACE_CARD;
  else if (strncmp(spec, "MIXER:", 6))
    die("ctl action \"%s\" wants MIXER: or CARD:", spec);
  snprintf(name, sizeof(name), "%.*s", (int)(eq - colon - 1), colon + 1);
  for (p = eq + 1; *p && nv < 8; nv++) {
    v[nv] = strtol(p, (char **)&p, 0);
    if (*p == ',')
      p++;
  }
  if (!nv)
    die("ctl action \"%s\" has no value", spec);
  snd_ctl_elem_id_alloca(&id);
  snd_ctl_elem_info_alloca(&info);
  snd_ctl_elem_id_set_interface(id, iface);
  snd_ctl_elem_id_set_name(id, name);
  snd_ctl_elem_info_set_id(info, id);
  if (snd_ctl_elem_info(ctl, info) < 0)
    die("no control \"%s\"", spec);
  count = snd_ctl_elem_info_get_count(info);
  if (snd_ctl_elem_value_malloc(&val) < 0)
    die("out of memory");
  snd_ctl_elem_value_set_id(val, id);
  for (i = 0; i < count; i++) {
    long x = v[i < nv ? i : nv - 1];

    switch (snd_ctl_elem_info_get_type(info)) {
    case SND_CTL_ELEM_TYPE_BOOLEAN:
      snd_ctl_elem_value_set_boolean(val, i, x != 0);
      break;
    case SND_CTL_ELEM_TYPE_INTEGER:
      snd_ctl_elem_value_set_integer(val, i, x);
      break;
    case SND_CTL_ELEM_TYPE_ENUMERATED:
      snd_ctl_elem_value_set_enumerated(val, i, x);
      break;
    default:
      die("control \"%s\" has a type s3drun can't set", spec);
    }
  }
  return val;
}

static void read_schedule(const char *path) {
  FILE *f = fopen(path, "r");
  char line[300];
  long long last = -1;

  if (!f)
    die("can't open %s", path);
  while (fgets(line, sizeof(line), f)) {
    struct action *a = &acts[n_acts];
    char kind[16], *rest;
    int used = 0;

    line[strcspn(line, "\r\n")] = 0;
    if (!line[0] || line[0] == '#')
      continue;
    if (n_acts == MAX_ACTIONS)
      die("%s: more than %d actions", path, MAX_ACTIONS);
    if (sscanf(line, "%lld %15s %n", &a->frame, kind, &used) < 2 || !used)
      die("bad schedule line \"%s\"", line);
    if (a->frame < last)
      die("%s: frames out of order at \"%s\"", path, line);
    last = a->frame;
    rest = line + used;
    snprintf(a->text, sizeof(a->text), "%s", rest);
    if (!strcmp(kind, "ctl")) {
      a->kind = A_CTL;
      a->ctl = resolve_ctl(rest);
    } else if (!strcmp(kind, "reg")) {
      a->kind = A_REG;
      if (sscanf(rest, "%x=%x", &a->reg, &a->value) != 2)
        die("bad reg action \"%s\"", line);
    } else if (!strcmp(kind, "pulse")) {
      a->kind = A_PULSE;
      a->value = atoi(rest);
    } else if (!strcmp(kind, "sysfs")) {
      a->kind = A_SYSFS;
      if (!strchr(rest, '='))
        die("bad sysfs action \"%s\"", line);
    } else if (!strcmp(kind, "mark")) {
      a->kind = A_MARK;
    } else {
      die("unknown action \"%s\"", kind);
    }
    n_acts++;
  }
  fclose(f);
}

static void spin_until(long long t) {
  while (now_ns() < t)
    ;
}

// runs one action and logs its time: A FRAME T_BEFORE T_AFTER KIND TEXT
static void run_action(struct action *a) {
  long long t0 = now_ns(), t1;
  int err = 0, v;

  switch (a->kind) {
  case A_CTL:
    err = snd_ctl_elem_write(ctl, a->ctl);
    break;
  case A_REG:
    v = a->value;
    err = hw_fd < 0 ? -ENODEV : hw_reg(1, a->reg, &v);
    break;
  case A_PULSE: {
    int old = 0, low;

    err = hw_fd < 0 ? -ENODEV : hw_reg(0, 0x50, &old);
    if (err)
      break;
    low = old & ~4;
    err = hw_reg(1, 0x50, &low);
    t1 = now_ns();
    if (!err)
      spin_until(t1 + a->value * 1000LL);
    v = old;
    if (!err)
      err = hw_reg(1, 0x50, &v);
    logf_("P %lld %lld %02X\n", t1, now_ns(), old);
    break;
  }
  case A_SYSFS: {
    char path[200];
    const char *eq = strchr(a->text, '=');
    int fd;

    snprintf(path, sizeof(path), "%.*s", (int)(eq - a->text), a->text);
    fd = open(path, O_WRONLY);
    if (fd < 0 || write(fd, eq + 1, strlen(eq + 1)) < 0)
      err = -errno;
    if (fd >= 0)
      close(fd);
    break;
  }
  default:
    break;
  }
  t1 = now_ns();
  logf_("A %lld %lld %lld %d %s%s%s\n", a->frame, t0, t1, a->kind, a->text,
        err ? " ERROR " : "", err ? strerror(-err) : "");
  if (err)
    fprintf(stderr, "s3drun: action \"%s\" failed: %s\n", a->text,
            strerror(-err));
}

static int card_of(snd_pcm_t *pcm) {
  snd_pcm_info_t *info;

  snd_pcm_info_alloca(&info);
  if (snd_pcm_info(pcm, info) < 0)
    return -1;
  return snd_pcm_info_get_card(info);
}

static void usage(void) {
  fprintf(stderr, "usage: s3drun -p PLAY -c CAP -i VECTOR.wav -o TAKE.wav [-C "
                  "CAP2 -O TAKE2.wav]\n"
                  "              [-s SCHEDULE] [-l LOG] [-k CARD] [-t TAIL_MS] "
                  "[-f PERIOD] [-n PERIODS]\n"
                  "              [-w REGS[@MS]]...\n");
  exit(2);
}

int main(int argc, char **argv) {
  struct stream play = {0}, cap[2] = {{0}};
  const char *vec = NULL, *sched = NULL, *logpath = NULL, *card = "ES1869";
  snd_pcm_uframes_t period = 512;
  unsigned periods = 4;
  int ncap = 0, tail_ms = 500, chans = 0, bytes = 0, opt, i, linked = 0,
      xrun = 0;
  long long vframes, total, next_act = 0;
  uint8_t *data, hdr[44];
  char name[64];
  struct sched_param sp;

  while ((opt = getopt(argc, argv, "p:c:C:i:o:O:s:l:k:t:f:n:w:")) != -1) {
    switch (opt) {
    case 'p':
      play.dev = optarg;
      break;
    case 'c':
      cap[0].dev = optarg;
      break;
    case 'C':
      cap[1].dev = optarg;
      break;
    case 'i':
      vec = optarg;
      break;
    case 'o':
      cap[0].path = optarg;
      break;
    case 'O':
      cap[1].path = optarg;
      break;
    case 's':
      sched = optarg;
      break;
    case 'l':
      logpath = optarg;
      break;
    case 'k':
      card = optarg;
      break;
    case 't':
      tail_ms = atoi(optarg);
      break;
    case 'f':
      period = strtoul(optarg, NULL, 0);
      break;
    case 'n':
      periods = strtoul(optarg, NULL, 0);
      break;
    case 'w':
      add_watch(optarg);
      break;
    default:
      usage();
    }
  }
  if (!play.dev || !cap[0].dev || !vec || !cap[0].path ||
      (cap[1].dev && !cap[1].path))
    usage();
  ncap = cap[1].dev ? 2 : 1;
  logbuf = malloc(LOG_SIZE);
  if (!logbuf)
    die("out of memory");
  data = read_wav(vec, &chans, &bytes, &rate, &vframes);
  logf_("V %s %d %d %u %lld\n", vec, chans, bytes * 8, rate, vframes);

  // the controls and the register hwdep of the card under test
  snprintf(name, sizeof(name), "hw:%s", card);
  if (snd_ctl_open(&ctl, name, 0) < 0)
    die("can't open %s", name);
  i = snd_card_get_index(card);
  if (i >= 0) {
    snprintf(name, sizeof(name), "/dev/snd/hwC%dD%d", i, ES1869_HWDEP_REGS);
    hw_fd = open(name, O_RDWR);
    if (hw_fd < 0)
      hw_fd = open(name, O_RDONLY);
  }
  if (sched)
    read_schedule(sched);

  play.tag = 'p';
  open_pcm(&play, SND_PCM_STREAM_PLAYBACK,
           bytes == 2 ? SND_PCM_FORMAT_S16_LE : SND_PCM_FORMAT_S24_3LE, chans,
           period, periods);
  for (i = 0; i < ncap; i++) {
    cap[i].tag = i ? 'k' : 'c';
    open_pcm(&cap[i], SND_PCM_STREAM_CAPTURE, SND_PCM_FORMAT_S24_3LE, 2, period,
             periods * 2);
    cap[i].out = fopen(cap[i].path, "wb");
    if (!cap[i].out)
      die("can't write %s", cap[i].path);
    wav_header(hdr, 2, cap[i].bytes, 0);
    fwrite(hdr, 1, 44, cap[i].out);
  }
  if (card_of(play.pcm) == card_of(cap[0].pcm) &&
      snd_pcm_link(cap[0].pcm, play.pcm) == 0)
    linked = 1;
  logf_("L %d\n", linked);

  // real time, where allowed
  if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0)
    logf_("W mlockall %s\n", strerror(errno));
  sp.sched_priority = 50;
  if (sched_setscheduler(0, SCHED_FIFO, &sp) < 0)
    logf_("W sched %s\n", strerror(errno));

  reg_dump("start");
  total = vframes + (long long)rate * tail_ms / 1000;

  // fill the playback buffer, then start
  for (;;) {
    snd_pcm_sframes_t av = snd_pcm_avail_update(play.pcm);
    snd_pcm_sframes_t n;

    if (av <= 0)
      break;
    n = av;
    if (play.frames + n > vframes)
      n = vframes - play.frames;
    if (n <= 0)
      break;
    n = snd_pcm_writei(play.pcm, data + play.frames * chans * bytes, n);
    if (n <= 0)
      break;
    play.frames += n;
  }
  logf_("T start %lld\n", now_ns());
  if (linked) {
    snd_pcm_start(cap[0].pcm);
  } else {
    snd_pcm_start(cap[0].pcm);
    snd_pcm_start(play.pcm);
  }
  if (ncap > 1)
    snd_pcm_start(cap[1].pcm);
  logf_("T started %lld\n", now_ns());

  while (!xrun) {
    struct pollfd pfd[8];
    int np = 0, done = 1;
    long long t = now_ns();
    snd_pcm_sframes_t av, n;

    // playback: the vector, then silence until every capture is done
    av = snd_pcm_avail_update(play.pcm);
    if (av == -EPIPE) {
      logf_("X p %lld\n", t);
      xrun = 1;
      break;
    }
    while (av > 0) {
      static uint8_t zero[8192 * 6];
      uint8_t *src = zero;

      n = av;
      if (play.frames < vframes) {
        if (play.frames + n > vframes)
          n = vframes - play.frames;
        src = data + play.frames * chans * bytes;
      } else if (n > 8192) {
        n = 8192;
      }
      n = snd_pcm_writei(play.pcm, src, n);
      if (n <= 0)
        break;
      play.frames += n;
      av -= n;
    }
    // captures
    for (i = 0; i < ncap; i++) {
      struct stream *c = &cap[i];
      static uint8_t buf[8192 * 6];

      av = snd_pcm_avail_update(c->pcm);
      if (av == -EPIPE) {
        logf_("X %c %lld\n", c->tag, t);
        xrun = 1;
        break;
      }
      while (av > 0 && c->frames < total) {
        n = av > 8192 ? 8192 : av;
        if (c->frames + n > total)
          n = total - c->frames;
        n = snd_pcm_readi(c->pcm, buf, n);
        if (n <= 0)
          break;
        fwrite(buf, 1, n * c->chans * c->bytes, c->out);
        c->data_bytes += n * c->chans * c->bytes;
        c->frames += n;
        av -= n;
      }
      if (c->frames < total)
        done = 0;
    }
    // due actions, by the vector's playing frame
    while (next_act < n_acts) {
      snd_pcm_sframes_t delay = 0;

      if (snd_pcm_delay(play.pcm, &delay) < 0)
        break;
      if (play.frames - delay < acts[next_act].frame)
        break;
      run_action(&acts[next_act++]);
    }
    // watched registers
    for (i = 0; i < n_watch && hw_fd >= 0; i++)
      if (t >= watches[i].next) {
        watch_scan(&watches[i]);
        watches[i].next = t + watches[i].period_ns;
      }
    // status lines
    if (t >= play.next_status) {
      status_line(&play);
      play.next_status = t + STATUS_NS;
      for (i = 0; i < ncap; i++)
        status_line(&cap[i]);
    }
    if (done)
      break;
    np = snd_pcm_poll_descriptors(play.pcm, pfd, 4);
    for (i = 0; i < ncap && np < 8; i++)
      np += snd_pcm_poll_descriptors(cap[i].pcm, pfd + np, 8 - np);
    poll(pfd, np, 2);
  }
  logf_("T end %lld\n", now_ns());
  while (next_act < n_acts)
    logf_("A %lld - - %d %s NOT RUN\n", acts[next_act].frame,
          acts[next_act].kind, acts[next_act].text),
        next_act++;
  reg_dump("end");

  snd_pcm_drop(play.pcm);
  for (i = 0; i < ncap; i++) {
    snd_pcm_drop(cap[i].pcm);
    wav_header(hdr, 2, cap[i].bytes, cap[i].data_bytes);
    fseek(cap[i].out, 0, SEEK_SET);
    fwrite(hdr, 1, 44, cap[i].out);
    if (fclose(cap[i].out))
      die("can't finish %s", cap[i].path);
  }
  if (logpath) {
    FILE *f = fopen(logpath, "w");

    if (!f || fwrite(logbuf, 1, log_len, f) != log_len || fclose(f))
      die("can't write %s", logpath);
  }
  if (xrun) {
    fprintf(stderr, "s3drun: xrun, the take is bad\n");
    return 3;
  }
  return 0;
}
