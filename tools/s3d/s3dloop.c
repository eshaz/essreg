/*
 * s3dloop feeds the ES1869's 3-D processor its own output again through the
 * host: it plays a program on Audio 2, records the processor's output on
 * Audio 1 (Capture Source 7, the 3-D output before the master volume), and
 * adds what it recorded back into what it plays, a delay later and at a
 * gain, so that each echo passes through the effect once more. The
 * recording goes to a WAV file for the analysis.
 *
 * Usage:
 *   `s3dloop -d DEV -i PROGRAM.wav -o TAKE.wav [-D DELAY_MS] [-g GAIN_DB]
 *    [-f PERIOD] [-n PERIODS]`
 *
 * Notes:
 *
 * The program is 16-bit stereo at 48 kHz. The capture starts first and the
 * playback right after it, both on the card's one clock (the driver doesn't
 * start a linked capture with its playback), and the loop moves a period
 * at a time: it reads a period of the recording, then
 * writes a period of the program plus the recording from DELAY earlier at
 * GAIN, saturated. A period is 1024 frames and a buffer 8 of them by
 * default, because the driver feeds Audio 2 from a ring of its own on a
 * timer, so a write can wait while the capture runs on; two periods are
 * queued ahead, which sets the loop's own delay, and the playback starts
 * again by itself after an underrun. An echo comes back DELAY plus the card's
 * own round trip after the sound it repeats, which the take shows. The loop
 * ends with the program, and a gain of 0 dB or more is refused: the effect
 * alone lifts the side by up to 17 dB, so a loop near unity rings.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include <alsa/asoundlib.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RATE 48000

static void die(const char *fmt, const char *a, const char *b) {
  fprintf(stderr, "s3dloop: ");
  fprintf(stderr, fmt, a, b);
  fputc('\n', stderr);
  exit(1);
}

// a 16-bit stereo 48 kHz WAV's samples, and how many frames
static int16_t *wav_read(const char *path, long *frames) {
  unsigned char h[12], c[8];
  uint32_t size;
  int16_t *x = 0;
  int fmt_ok = 0;
  FILE *f = fopen(path, "rb");

  if (!f || fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) ||
      memcmp(h + 8, "WAVE", 4))
    die("%s: not a WAV file%s", path, "");
  while (fread(c, 1, 8, f) == 8) {
    size = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
    if (!memcmp(c, "fmt ", 4)) {
      unsigned char fm[16];

      if (size < 16 || fread(fm, 1, 16, f) != 16)
        break;
      fmt_ok = (fm[0] | fm[1] << 8) == 1 && (fm[2] | fm[3] << 8) == 2 &&
               (fm[4] | fm[5] << 8 | fm[6] << 16) == RATE &&
               (fm[14] | fm[15] << 8) == 16;
      fseek(f, (long)size - 16 + (size & 1), SEEK_CUR);
    } else if (!memcmp(c, "data", 4)) {
      if (!fmt_ok)
        break;
      x = malloc(size);
      if (!x || fread(x, 1, size, f) != size)
        die("%s: short data%s", path, "");
      *frames = (long)(size / 4);
      fclose(f);
      return x;
    } else {
      fseek(f, (long)size + (size & 1), SEEK_CUR);
    }
  }
  die("%s: needs 16-bit stereo at 48 kHz%s", path, "");
  return 0;
}

static void put32(unsigned char *b, uint32_t v) {
  b[0] = (unsigned char)v;
  b[1] = (unsigned char)(v >> 8);
  b[2] = (unsigned char)(v >> 16);
  b[3] = (unsigned char)(v >> 24);
}

// the WAV header for frames of 16-bit stereo at 48 kHz
static void wav_head(FILE *f, long frames) {
  unsigned char h[44] = "RIFF....WAVEfmt ";
  uint32_t data = (uint32_t)frames * 4;

  put32(h + 4, 36 + data);
  put32(h + 16, 16);
  h[20] = 1, h[21] = 0, h[22] = 2, h[23] = 0;
  put32(h + 24, RATE);
  put32(h + 28, RATE * 4);
  h[32] = 4, h[33] = 0, h[34] = 16, h[35] = 0;
  memcpy(h + 36, "data", 4);
  put32(h + 40, data);
  fseek(f, 0, SEEK_SET);
  fwrite(h, 1, 44, f);
}

// a stream that starts by itself once start frames wait, or never (0)
static snd_pcm_t *pcm_open(const char *dev, snd_pcm_stream_t dir,
                           snd_pcm_uframes_t period, unsigned periods,
                           snd_pcm_uframes_t start) {
  snd_pcm_hw_params_t *hw;
  snd_pcm_sw_params_t *sw;
  snd_pcm_uframes_t buf = period * periods;
  snd_pcm_t *p;
  int err = snd_pcm_open(&p, dev, dir, 0);

  if (err < 0)
    die("%s: %s", dev, snd_strerror(err));
  snd_pcm_hw_params_alloca(&hw);
  snd_pcm_hw_params_any(p, hw);
  snd_pcm_hw_params_set_rate_resample(p, hw, 0);
  if (snd_pcm_hw_params_set_access(p, hw, SND_PCM_ACCESS_RW_INTERLEAVED) < 0 ||
      snd_pcm_hw_params_set_format(p, hw, SND_PCM_FORMAT_S16_LE) < 0 ||
      snd_pcm_hw_params_set_channels(p, hw, 2) < 0 ||
      snd_pcm_hw_params_set_rate(p, hw, RATE, 0) < 0)
    die("%s: no 16-bit stereo at 48 kHz%s", dev, "");
  snd_pcm_hw_params_set_period_size_near(p, hw, &period, 0);
  snd_pcm_hw_params_set_buffer_size_near(p, hw, &buf);
  if ((err = snd_pcm_hw_params(p, hw)) < 0)
    die("%s: %s", dev, snd_strerror(err));
  snd_pcm_sw_params_alloca(&sw);
  snd_pcm_sw_params_current(p, sw);
  snd_pcm_sw_params_set_start_threshold(
      p, sw, start ? start : (snd_pcm_uframes_t)-1 >> 1);
  if ((err = snd_pcm_sw_params(p, sw)) < 0)
    die("%s: %s", dev, snd_strerror(err));
  return p;
}

static int16_t sat(long v) {
  return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

int main(int argc, char **argv) {
  const char *dev = "hw:ES1869,0", *in = 0, *out = 0;
  double delay_ms = 200, gain_db = -12;
  snd_pcm_uframes_t period = 1024;
  unsigned periods = 8;
  long frames, done = 0, ring_n, w = 0, d, i, k, n;
  int16_t *prog, *ring, *rec, *play;
  long gain_q15;
  snd_pcm_t *pp, *pc;
  FILE *fo;
  int c, err, xruns = 0;

  while ((c = getopt(argc, argv, "d:i:o:D:g:f:n:")) != -1) {
    switch (c) {
    case 'd':
      dev = optarg;
      break;
    case 'i':
      in = optarg;
      break;
    case 'o':
      out = optarg;
      break;
    case 'D':
      delay_ms = atof(optarg);
      break;
    case 'g':
      gain_db = atof(optarg);
      break;
    case 'f':
      period = (snd_pcm_uframes_t)atol(optarg);
      break;
    case 'n':
      periods = (unsigned)atoi(optarg);
      break;
    default:
      die("usage: s3dloop -d DEV -i PROGRAM.wav -o TAKE.wav [-D MS] [-g DB] "
          "[-f PERIOD] [-n PERIODS]%s%s",
          "", "");
    }
  }
  if (!in || !out)
    die("needs -i and -o%s%s", "", "");
  if (gain_db >= 0)
    die("a gain of 0 dB or more rings%s%s", "", "");
  prog = wav_read(in, &frames);
  gain_q15 = lround(32768.0 * pow(10, gain_db / 20));
  d = lround(delay_ms * RATE / 1000);
  ring_n = d + (long)period * 4;
  ring = calloc((size_t)ring_n * 2, sizeof(int16_t));
  rec = malloc(period * 4);
  play = malloc(period * 4);
  fo = fopen(out, "wb");
  if (!ring || !rec || !play || !fo)
    die("no memory or no %s%s", out, "");
  wav_head(fo, 0);
  // the playback starts by itself once two periods wait, then and after an
  // underrun alike
  pp = pcm_open(dev, SND_PCM_STREAM_PLAYBACK, period, periods, 2 * period);
  pc = pcm_open(dev, SND_PCM_STREAM_CAPTURE, period, periods, 0);
  if ((err = snd_pcm_start(pc)) < 0)
    die("capture: %s%s", snd_strerror(err), "");
  memset(play, 0, period * 4);
  snd_pcm_writei(pp, play, period);
  snd_pcm_writei(pp, play, period);
  while (done < frames) {
    if (snd_pcm_wait(pc, 1000) == 0)
      die("the capture stopped%s%s", "", "");
    n = snd_pcm_readi(pc, rec, period);
    if (n < 0) {
      xruns++;
      snd_pcm_prepare(pc);
      snd_pcm_start(pc);
      continue;
    }
    fwrite(rec, 4, (size_t)n, fo);
    for (i = 0; i < n; i++, w = (w + 1) % ring_n) {
      // the recording from d frames earlier, at the gain, onto the program
      k = (w - d + ring_n) % ring_n;
      for (c = 0; c < 2; c++) {
        long x = done + i < frames ? prog[(done + i) * 2 + c] : 0;

        play[i * 2 + c] = sat(x + ((long)ring[k * 2 + c] * gain_q15 >> 15));
      }
      ring[w * 2] = rec[i * 2];
      ring[w * 2 + 1] = rec[i * 2 + 1];
    }
    err = (int)snd_pcm_writei(pp, play, (snd_pcm_uframes_t)n);
    if (err < 0) {
      xruns++;
      snd_pcm_prepare(pp);
      snd_pcm_writei(pp, play, (snd_pcm_uframes_t)n);
    }
    done += n;
  }
  snd_pcm_drop(pp);
  snd_pcm_drop(pc);
  wav_head(fo, done);
  fclose(fo);
  printf("s3dloop: %ld frames, delay %ld frames, gain %.1f dB, %d xruns\n",
         done, d, gain_db, xruns);
  return xruns ? 2 : 0;
}
