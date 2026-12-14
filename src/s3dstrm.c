/*
 * The processor's output stream as meters and a goniometer (see
 * s3dstrm.h).
 *
 * Notes:
 *
 * The C kernels say what each kernel gives, and the MMX ones follow them
 * step for step: the sums are exact in 32 bits for S3DS_MAX samples (the
 * samples lose 4 bits first), a right shift of a negative number is the
 * floor in both, and the phosphor saturates at 255 in any order. The
 * meters work in integers too, so that every build shows the same.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "s3dstrm.h"

#if defined(ESS_HOST) && defined(__GNUC__) &&                                  \
    (defined(__i386__) || defined(__x86_64__))
#define S3DS_GCC_MMX 1
#include <mmintrin.h>
#endif

#define VU_MS 300      // the VU's time constant
#define HOLD_MS 1500   // how long a peak holds
#define FALL_PER_S 200 // and then falls, 0.1 dB a second
#define GLOW_MS 400    // the phosphor fades out in this long
#define HIT 64         // what a sample lights
#define DC_L 182       // the port's offsets in silence (S3DMEASURE.md)
#define DC_R (-586)
#define ZOOM_K 360448L // the gain that puts an rms of 1 at 11 pixels
#define SILENT 256     // a mean square under -66 dB of the port's scale

// the phosphor stays in the default data: a second data segment would let
// Windows run only one copy of ess3d, whose commands are copies of their own
static u8 phos[S3DS_AREA];
static s16 buf[2 * S3DS_BURST];

// --- the kernels in C --------------------------------------------------------

static s16 sat16(s32 v) {
  return (s16)(v > 32767 ? 32767 : v < -32768L ? -32768L : v);
}

// a port word as a signed number
static s16 word(const u8 *p) {
  return (s16)((u16)(p[0] | (u16)p[1] << 8) ^ 0x8000u);
}

// |v|, 32767 for -32768
static u16 mag(s16 v) { return (u16)(v < 0 ? (v == -32768 ? 32767 : -v) : v); }

static void S3DS_CALL convert_c(s16 *out, const u8 *raw, unsigned n, s16 dcl,
                                s16 dcr) {
  unsigned i;

  for (i = 0; i < n; i++, raw += 4, out += 2) {
    out[0] = sat16((s32)dcl - word(raw));
    out[1] = sat16((s32)dcr - word(raw + 2));
  }
}

static void S3DS_CALL measure_c(const s16 *x, unsigned n, struct s3ds_sums *s) {
  s32 ll = 0, rr = 0, lr = 0, sl = 0, sr = 0;
  u16 pl = 0, pr = 0, a;
  s16 l4, r4;
  unsigned i;

  for (i = 0; i < n; i++, x += 2) {
    // an arithmetic shift, as both compilers make it
    l4 = (s16)(x[0] >> 4);
    r4 = (s16)(x[1] >> 4);
    ll += (s32)l4 * l4;
    rr += (s32)r4 * r4;
    lr += (s32)l4 * r4;
    sl += x[0];
    sr += x[1];
    a = mag(x[0]);
    if (a > pl)
      pl = a;
    a = mag(x[1]);
    if (a > pr)
      pr = a;
  }
  s->ll = ll;
  s->rr = rr;
  s->lr = lr;
  s->l = sl;
  s->r = sr;
  s->pl = pl;
  s->pr = pr;
}

static void S3DS_CALL decay_c(u8 *p, unsigned n, u8 amount) {
  unsigned i;

  for (i = 0; i < n; i++)
    p[i] = (u8)(p[i] > amount ? p[i] - amount : 0);
}

static void S3DS_CALL plot_c(u8 *p, const s16 *x, unsigned n, s16 k, u8 inc) {
  s32 l, r, dx, dy;
  u8 *q;
  unsigned i;

  for (i = 0; i < n; i++, x += 2) {
    l = x[0];
    r = x[1];
    dx = S3DS_MID + ((r - l) * k >> 16);
    dy = S3DS_MID + (-(l + r) * k >> 16);
    if (dx < 0 || dx >= S3DS_SIDE || dy < 0 || dy >= S3DS_SIDE)
      continue;
    q = p + (unsigned)dy * S3DS_SIDE + (unsigned)dx;
    *q = (u8)(*q > 255 - inc ? 255 : *q + inc);
  }
}

static void S3DS_CALL shade_c(u8 *row, const u8 *src, unsigned n, u8 base) {
  unsigned i;

  for (i = 0; i < n; i++)
    if (src[i])
      row[i] = (u8)(base + (src[i] >> 5));
}

// --- the kernels with MMX ----------------------------------------------------

#ifdef S3DS_GCC_MMX

#define MMX __attribute__((target("mmx")))

MMX static __m64 load(const void *p) {
  __m64 v;

  memcpy(&v, p, 8);
  return v;
}

MMX static void store(void *p, __m64 v) { memcpy(p, &v, 8); }

MMX static s32 low32(__m64 v) { return (s32)_mm_cvtsi64_si32(v); }

// the two dwords of v added, as 32 bits wrap
MMX static s32 hsum(__m64 v) {
  return (s32)(int)((unsigned)low32(v) + (unsigned)low32(_mm_srli_si64(v, 32)));
}

MMX static void convert_mmx(s16 *out, const u8 *raw, unsigned n, s16 dcl,
                            s16 dcr) {
  __m64 flip = _mm_set1_pi16((short)0x8000);
  __m64 dc = _mm_set_pi16(dcr, dcl, dcr, dcl);
  unsigned i;

  for (i = 0; i < n; i += 2)
    store(out + 2 * i,
          _mm_subs_pi16(dc, _mm_xor_si64(load(raw + 4 * i), flip)));
  _mm_empty();
}

MMX static void measure_mmx(const s16 *x, unsigned n, struct s3ds_sums *s) {
  __m64 lo = _mm_set_pi16(0, -1, 0, -1), hi = _mm_set_pi16(-1, 0, -1, 0);
  __m64 one_l = _mm_set_pi16(0, 1, 0, 1), one_r = _mm_set_pi16(1, 0, 1, 0);
  __m64 ll = _mm_setzero_si64(), rr = ll, lr = ll, sl = ll, sr = ll, pk = ll;
  __m64 v, v4, a, sg;
  u16 p[4];
  unsigned i;

  for (i = 0; i < n; i += 2) {
    v = load(x + 2 * i);
    v4 = _mm_srai_pi16(v, 4);
    ll = _mm_add_pi32(ll, _mm_madd_pi16(v4, _mm_and_si64(v4, lo)));
    rr = _mm_add_pi32(rr, _mm_madd_pi16(v4, _mm_and_si64(v4, hi)));
    lr = _mm_add_pi32(lr, _mm_madd_pi16(v4, _mm_srli_pi32(v4, 16)));
    sl = _mm_add_pi32(sl, _mm_madd_pi16(v, one_l));
    sr = _mm_add_pi32(sr, _mm_madd_pi16(v, one_r));
    // |v|, saturated, and the larger of it and the peak so far
    sg = _mm_srai_pi16(v, 15);
    a = _mm_subs_pi16(_mm_xor_si64(v, sg), sg);
    pk = _mm_add_pi16(pk, _mm_subs_pu16(a, pk));
  }
  s->ll = hsum(ll);
  s->rr = hsum(rr);
  s->lr = hsum(lr);
  s->l = hsum(sl);
  s->r = hsum(sr);
  store(p, pk);
  _mm_empty();
  s->pl = p[0] > p[2] ? p[0] : p[2];
  s->pr = p[1] > p[3] ? p[1] : p[3];
}

MMX static void decay_mmx(u8 *p, unsigned n, u8 amount) {
  __m64 a = _mm_set1_pi8((char)amount);
  unsigned i;

  for (i = 0; i < n; i += 8)
    store(p + i, _mm_subs_pu8(load(p + i), a));
  _mm_empty();
}

MMX static void plot_mmx(u8 *p, const s16 *x, unsigned n, s16 k, u8 inc) {
  __m64 kx = _mm_set_pi16(k, (short)-k, k, (short)-k);
  __m64 ky = _mm_set1_pi16((short)-k);
  __m64 mid = _mm_set1_pi16(S3DS_MID);
  __m64 v, d;
  s16 c[4];
  u8 *q;
  unsigned i, j;

  for (i = 0; i < n; i += 2) {
    v = load(x + 2 * i);
    d = _mm_packs_pi32(_mm_srai_pi32(_mm_madd_pi16(v, kx), 16),
                       _mm_srai_pi32(_mm_madd_pi16(v, ky), 16));
    store(c, _mm_add_pi16(d, mid));
    for (j = 0; j < 2; j++) {
      if ((u16)c[j] >= S3DS_SIDE || (u16)c[2 + j] >= S3DS_SIDE)
        continue;
      q = p + (unsigned)c[2 + j] * S3DS_SIDE + (unsigned)c[j];
      *q = (u8)(*q > 255 - inc ? 255 : *q + inc);
    }
  }
  _mm_empty();
}

MMX static void shade_mmx(u8 *row, const u8 *src, unsigned n, u8 base) {
  __m64 seven = _mm_set1_pi8(7), b = _mm_set1_pi8((char)base);
  __m64 zero = _mm_setzero_si64(), s, idx, dark;
  unsigned i;

  for (i = 0; i < n; i += 8) {
    s = load(src + i);
    idx = _mm_add_pi8(_mm_and_si64(_mm_srli_pi16(s, 5), seven), b);
    dark = _mm_cmpeq_pi8(s, zero);
    store(row + i, _mm_or_si64(_mm_and_si64(dark, load(row + i)),
                               _mm_andnot_si64(dark, idx)));
  }
  _mm_empty();
}

int s3ds_has_mmx(void) { return __builtin_cpu_supports("mmx"); }

#elif !defined(ESS_HOST)

// src/win/s3dmmx.asm
int S3DS_CALL s3dsm_cpu(void);
void S3DS_CALL s3dsm_convert(s16 *out, const u8 *raw, unsigned n, s16 dcl,
                             s16 dcr);
void S3DS_CALL s3dsm_measure(const s16 *x, unsigned n, struct s3ds_sums *s);
void S3DS_CALL s3dsm_decay(u8 *p, unsigned n, u8 amount);
void S3DS_CALL s3dsm_plot(u8 *p, const s16 *x, unsigned n, s16 k, u8 inc);
void S3DS_CALL s3dsm_shade(u8 *row, const u8 *src, unsigned n, u8 base);
#define convert_mmx s3dsm_convert
#define measure_mmx s3dsm_measure
#define decay_mmx s3dsm_decay
#define plot_mmx s3dsm_plot
#define shade_mmx s3dsm_shade
#define S3DS_ASM_MMX 1

int s3ds_has_mmx(void) { return s3dsm_cpu(); }

#else

int s3ds_has_mmx(void) { return 0; }

#endif

// --- the kernels' choice -----------------------------------------------------

struct kernels {
  void(S3DS_CALL *convert)(s16 *, const u8 *, unsigned, s16, s16);
  void(S3DS_CALL *measure)(const s16 *, unsigned, struct s3ds_sums *);
  void(S3DS_CALL *decay)(u8 *, unsigned, u8);
  void(S3DS_CALL *plot)(u8 *, const s16 *, unsigned, s16, u8);
  void(S3DS_CALL *shade)(u8 *, const u8 *, unsigned, u8);
};

static const struct kernels in_c = {convert_c, measure_c, decay_c, plot_c,
                                    shade_c};
#if defined(S3DS_GCC_MMX) || defined(S3DS_ASM_MMX)
static const struct kernels in_mmx = {convert_mmx, measure_mmx, decay_mmx,
                                      plot_mmx, shade_mmx};
#endif
static const struct kernels *kern;

static const struct kernels *chosen(void) {
  if (!kern)
    s3ds_use_mmx(1);
  return kern;
}

void s3ds_use_mmx(int on) {
  kern = &in_c;
#if defined(S3DS_GCC_MMX) || defined(S3DS_ASM_MMX)
  if (on && s3ds_has_mmx())
    kern = &in_mmx;
#else
  (void)on;
#endif
}

int s3ds_mmx(void) { return chosen() != &in_c; }

void s3ds_convert(s16 *out, const u8 *raw, unsigned n, s16 dcl, s16 dcr) {
  chosen()->convert(out, raw, n, dcl, dcr);
}

void s3ds_measure(const s16 *x, unsigned n, struct s3ds_sums *s) {
  chosen()->measure(x, n, s);
}

void s3ds_decay(u8 *p, unsigned n, u8 amount) { chosen()->decay(p, n, amount); }

void s3ds_plot(u8 *p, const s16 *x, unsigned n, s16 k, u8 inc) {
  chosen()->plot(p, x, n, k, inc);
}

void s3ds_shade(u8 *row, const u8 *src, unsigned n, u8 base) {
  chosen()->shade(row, src, n, base);
}

// --- the meters --------------------------------------------------------------

s16 s3ds_db10(u32 v) {
  u32 m;
  s32 l2;
  int b = 0, i;

  if (!v)
    return -1;
  while (v >> b > 1)
    b++;
  // the mantissa in [1, 2) in 15 bits, squared for each bit of the log
  m = b >= 15 ? v >> (b - 15) : v << (15 - b);
  l2 = (s32)b << 8;
  for (i = 7; i >= 0; i--) {
    m = m * m >> 15;
    if (m >= 0x10000L) {
      m >>= 1;
      l2 += 1L << i;
    }
  }
  // 10 log10(2) = 3.0103 dB a bit
  return (s16)((l2 * 30103L + 128000L) / 256000L);
}

static u16 isqrt(u32 v) {
  u32 r = 0, b = 1UL << 30;

  while (b > v)
    b >>= 2;
  while (b) {
    if (v >= r + b) {
      v -= r + b;
      r = (r >> 1) + b;
    } else {
      r >>= 1;
    }
    b >>= 2;
  }
  return (u16)r;
}

// a mean square in the port's units as a level against its full scale
static s16 level(u32 ms) {
  static s16 full;
  s16 v;

  if (!full)
    full = s3ds_db10(32767UL * 32767UL);
  if (!ms)
    return S3DS_FLOOR;
  v = (s16)(s3ds_db10(ms) - full + S3DS_TOP);
  return v < S3DS_FLOOR ? S3DS_FLOOR : v > S3DS_TOP ? S3DS_TOP : v;
}

void s3ds_reset(struct s3ds *s) {
  memset(s, 0, sizeof(*s));
  s->dc[0] = DC_L * 16L;
  s->dc[1] = DC_R * 16L;
  s->peak[0] = s->peak[1] = S3DS_FLOOR;
  s->k = S3DS_K_FULL;
  s->fresh = 1;
  memset(phos, 0, sizeof(phos));
}

// v moved toward to by dt over dt + VU_MS, in 256ths, never past it and
// without overflow
static s32 follow(s32 v, s32 to, unsigned dt) {
  s32 a = (s32)dt * 256 / ((s32)dt + VU_MS), d = to - v;

  return v + d / 256 * a + d % 256 * a / 256;
}

void s3ds_feed(struct s3ds *s, const u8 *raw, unsigned n, unsigned dt) {
  struct s3ds_sums t, c;
  u32 ms[2];
  s32 lr, k;
  s16 p[2];
  unsigned glow, i, m;
  int ch, fresh = s->fresh || !s->have || dt > 1000;

  n &= ~1u;
  if (n > S3DS_BURST)
    n = S3DS_BURST;
  if (!n)
    return;
  s3ds_convert(buf, raw, n, (s16)((s->dc[0] + 8) >> 4),
               (s16)((s->dc[1] + 8) >> 4));
  // the means over the burst, of each kernel's share's sums
  memset(&t, 0, sizeof(t));
  for (i = 0; i < n; i += m) {
    m = n - i < S3DS_MAX ? n - i : S3DS_MAX;
    s3ds_measure(buf + 2 * i, m, &c);
    t.ll += c.ll / (s32)n;
    t.rr += c.rr / (s32)n;
    t.lr += c.lr / (s32)n;
    t.l += c.l;
    t.r += c.r;
    if (c.pl > t.pl)
      t.pl = c.pl;
    if (c.pr > t.pr)
      t.pr = c.pr;
  }
  ms[0] = (u32)t.ll << 8;
  ms[1] = (u32)t.rr << 8;
  lr = t.lr * 256;
  p[0] = level((u32)t.pl * t.pl);
  p[1] = level((u32)t.pr * t.pr);
  // the offsets follow what is left of them, a sixteenth a burst
  s->dc[0] -= t.l / (s32)n * (fresh ? 16 : 1);
  s->dc[1] -= t.r / (s32)n * (fresh ? 16 : 1);
  for (ch = 0; ch < 2; ch++) {
    s->ms[ch] = fresh ? ms[ch] : (u32)follow((s32)s->ms[ch], (s32)ms[ch], dt);
    if (fresh || p[ch] >= s->peak[ch]) {
      s->peak[ch] = p[ch];
      s->hold[ch] = HOLD_MS;
    } else if (s->hold[ch] > dt) {
      s->hold[ch] = (u16)(s->hold[ch] - dt);
    } else {
      s->hold[ch] = 0;
      s->peak[ch] = (s16)(s->peak[ch] - (s32)dt * FALL_PER_S / 1000);
      if (s->peak[ch] < p[ch])
        s->peak[ch] = p[ch];
    }
  }
  s->lr = fresh ? lr : follow(s->lr, lr, dt);
  // the goniometer's gain: the louder channel's rms at 11 pixels
  k = ZOOM_K / (s32)(isqrt(s->ms[0] > s->ms[1] ? s->ms[0] : s->ms[1]) | 1);
  if (k < S3DS_K_FULL)
    k = S3DS_K_FULL;
  if (k > 16 * S3DS_K_FULL)
    k = 16 * S3DS_K_FULL;
  s->k = (s16)(fresh ? k : s->k + (k - s->k) / 4);
  glow = fresh || dt >= GLOW_MS ? 255 : (unsigned)((u32)dt * 255 / GLOW_MS);
  s3ds_decay(phos, S3DS_AREA, (u8)glow);
  s3ds_plot(phos, buf, n, s->k, HIT);
  s->have = 1;
  s->fresh = 0;
}

s16 s3ds_vu(const struct s3ds *s, int ch) {
  return s->have ? level(s->ms[ch & 1]) : S3DS_FLOOR;
}

s16 s3ds_peak(const struct s3ds *s, int ch) {
  return s->have ? s->peak[ch & 1] : S3DS_FLOOR;
}

s16 s3ds_corr(const struct s3ds *s) {
  u32 a = s->ms[0], b = s->ms[1], big = a > b ? a : b;
  s32 lr = s->lr, v;
  int sh = 0;

  if (!s->have || !a || !b)
    return 0;
  // both under 2^16, so that their product fits
  while (big >> sh >= 0x10000L)
    sh++;
  a >>= sh;
  b >>= sh;
  if (!a || !b)
    return 0;
  v = (lr >> sh) * 100 / (s32)(isqrt(a * b) | 1);
  return (s16)(v > 100 ? 100 : v < -100 ? -100 : v);
}

s16 s3ds_width(const struct s3ds *s) {
  s32 q = (s32)((s->ms[0] >> 2) + (s->ms[1] >> 2)), h = s->lr / 2;
  s32 m = q + h, d = q - h, v;

  // nothing to tell apart in silence, as for the correlation
  if (!s->have || (m < SILENT && d < SILENT))
    return 0;
  if (m <= 0)
    return 400;
  if (d <= 0)
    return -400;
  v = s3ds_db10((u32)d) - s3ds_db10((u32)m);
  return (s16)(v > 400 ? 400 : v < -400 ? -400 : v);
}

s16 s3ds_zoom(const struct s3ds *s) {
  return (s16)((s3ds_db10((u32)s->k * (u32)s->k) -
                s3ds_db10((u32)S3DS_K_FULL * S3DS_K_FULL) + 5) /
               10);
}

u8 ESS_FAR *s3ds_phosphor(void) { return phos; }

// --- a stream without a chip -------------------------------------------------

// sin of a turn's a / 65536, in 16384ths, from a quarter wave every 1/256
static s16 sine(u16 a) {
  static const s16 q[65] = {
      0,     402,   804,   1205,  1606,  2006,  2404,  2801,  3196,  3590,
      3981,  4370,  4756,  5139,  5520,  5897,  6270,  6639,  7005,  7366,
      7723,  8076,  8423,  8765,  9102,  9434,  9760,  10080, 10394, 10702,
      11003, 11297, 11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395,
      13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978, 15137, 15286,
      15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261,
      16305, 16340, 16364, 16379, 16384};
  u16 p = (u16)(a & 0x3FFF), i, f;
  s16 v;

  // the second quarter of each half mirrors the first, and the second
  // half is the first negated
  if (a & 0x4000)
    p = (u16)(0x4000 - p);
  i = (u16)(p >> 8);
  f = (u16)(p & 255);
  v = q[i];
  if (f)
    v = (s16)(v + ((s32)(q[i + 1] - q[i]) * f >> 8));
  return (s16)(a & 0x8000 ? -v : v);
}

// the phase steps of 220, 330 and 440 Hz at 22050 a second, in 2^-32 turns
#define STEP_220 42852228UL
#define STEP_330 64278342UL
#define STEP_440 85704456UL

void s3ds_sim(u8 *raw, unsigned n, u32 *t, s16 width) {
  s32 m, sd, l, r, wl, wr;
  unsigned i;

  for (i = 0; i < n; i++, raw += 4) {
    u32 k = *t + i;

    // in 16384ths of the DAC's full scale
    m = ((s32)sine((u16)(k * STEP_220 >> 16)) * 5 +
         (s32)sine((u16)(k * STEP_330 >> 16)) * 3) /
        20;
    sd = (s32)sine((u16)((k * STEP_440 >> 16) + 0x2AAA)) / 4 * width / 256;
    l = m + sd;
    r = m - sd;
    // the port: inverted at 0.63 of its scale, offset, offset binary
    wl = DC_L - l * 20643 / 16384;
    wr = DC_R - r * 20643 / 16384;
    wl = (u16)sat16(wl) ^ 0x8000u;
    wr = (u16)sat16(wr) ^ 0x8000u;
    raw[0] = (u8)wl;
    raw[1] = (u8)(wl >> 8);
    raw[2] = (u8)wr;
    raw[3] = (u8)(wr >> 8);
  }
  *t += n;
}
