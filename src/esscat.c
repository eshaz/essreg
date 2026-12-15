/*
 * Tables and helpers for the ES1869 register catalog.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esscat.h"

#define REG(id, bank, ldn, addr, rflags, name, dspage)                         \
  {bank, ldn, addr, rflags, dspage, name},
#define FLD(id, reg, shift, width, kind, tier, fflags, en, page, fmt, key,     \
            label, help)
#define ENUM(id)
#define ENUMV(en, value, text)
const struct ess_reg ess_regs[R_COUNT] = {
#include "esscat.tbl"
};
#undef REG
#undef FLD

#define REG(id, bank, ldn, addr, rflags, name, dspage)
#define FLD(id, reg, shift, width, kind, tier, fflags, en, page, fmt, key,     \
            label, help)                                                       \
  {reg, shift, width, kind, tier, fflags, en, page, fmt, key, label, help},
const struct ess_field ess_fields[F_COUNT] = {
#include "esscat.tbl"
};
#undef FLD
#undef ENUMV

#define FLD(id, reg, shift, width, kind, tier, fflags, en, page, fmt, key,     \
            label, help)
#define ENUMV(en, value, text) {en, value, text},
const struct ess_enumv ess_enumvs[] = {
#include "esscat.tbl"
    {E_NONE, 0, 0}};
#undef REG
#undef FLD
#undef ENUM
#undef ENUMV

const unsigned ess_enumv_count = sizeof(ess_enumvs) / sizeof(ess_enumvs[0]) - 1;

const char *const ess_page_names[PG_COUNT] = {
    "Output mixer",        "Master volume",       "Record",
    "3-D, mic, MONO, I2S", "Serial / telegaming", "DACs and ADC",
    "Power & GPO",         "Status & interrupts", "Plug and Play",
    "SB compatible mixer"};

const char *const ess_tier_names[4] = {"read-only", "safe", "caution",
                                       "expert"};

const char *const ess_bank_names[BK_COUNT] = {"mixer",      "controller",
                                              "audio port", "config port",
                                              "PnP card",   "PnP device"};

u8 cat_max(const struct ess_field *f) { return (u8)((1u << f->width) - 1); }

u8 cat_mask(const struct ess_field *f) { return (u8)(cat_max(f) << f->shift); }

u8 cat_get(const struct ess_field *f, u8 raw) {
  return (u8)((raw >> f->shift) & cat_max(f));
}

u8 cat_set(const struct ess_field *f, u8 raw, u8 value) {
  u8 mask = cat_mask(f);
  return (u8)((raw & ~mask) | ((value << f->shift) & mask));
}

// sign in the top bit, and negative codes mean -(magnitude + 1) as in the
// ADC offset registers (DS p.71)
int cat_smag(const struct ess_field *f, u8 value) {
  u8 sign = (u8)(1u << (f->width - 1));
  int mag = value & (sign - 1);
  return (value & sign) ? -(mag + 1) : mag;
}

u8 cat_smag_code(const struct ess_field *f, int step) {
  u8 sign = (u8)(1u << (f->width - 1));
  if (step < 0)
    return (u8)(sign | ((-step - 1) & (sign - 1)));
  return (u8)(step & (sign - 1));
}

const char *cat_enum_text(u8 enum_id, u8 value) {
  unsigned i;
  for (i = 0; i < ess_enumv_count; i++)
    if (ess_enumvs[i].enum_id == enum_id && ess_enumvs[i].value == value)
      return ess_enumvs[i].text;
  return 0;
}

int cat_a1_like_70;

int cat_opt_ldn(int ldn, u8 hdr) {
  // the 25h bits of the optional devices, in the order they're numbered
  // after LDN 2 (DS p.30-32)
  static const u8 bits[4] = {0x01, 0x02, 0x04, 0x18};
  int i, n = 3;

  if (ldn < LDN_OPT || ldn > LDN_GP)
    return ldn;
  for (i = 0; i < ldn - LDN_OPT; i++)
    if (hdr & bits[i])
      n++;
  return (hdr & bits[ldn - LDN_OPT]) ? n : -1;
}

u32 cat_rate_a1(u8 raw) {
  // DS p.67: 397.7 kHz / (128 - x) or 795.5 kHz / (256 - x), or as 70h
  // when mixer 71h bit 5 is set (DS p.64)
  if (cat_a1_like_70)
    return cat_rate_70(raw);
  if (raw & 0x80)
    return 795500UL / (u32)(256 - raw);
  return 397700UL / (u32)(128 - raw);
}

u32 cat_rate_70(u8 raw) {
  // DS p.64: bit 7 picks the 768 kHz (48 kHz family) or 793.8 kHz
  // (44.1 kHz family) master clock, bits 6:0 are the divider
  u32 clock = (raw & 0x80) ? 768000UL : 793800UL;
  return clock / (u32)(128 - (raw & 0x7F));
}

u32 cat_filter(u8 raw) {
  // filter clock divider: 7.16 MHz / (256 - x)
  return 7160000UL / (u32)(256 - raw);
}

int cat_adc_offset(u8 raw) {
  // DS p.71: 64 * bits[3:0], or -64 * (bits[3:0] + 1) when bit 4 is set
  if (raw & 0x10)
    return -64 * ((raw & 0x0F) + 1);
  return 64 * (raw & 0x0F);
}

// the 3-D effect as the cards measured it (docs/SPATIALIZER.md): the
// copy's peak at 52h 3Fh, the counter at FCh, in hundredths of a dB; 54h's
// and 56h's levels, the value over 91.2 times the M; the fall over n + 1,
// in hundredths of a dB a second, a step of 0.1875 dB every 16 periods of
// the effect's 22050 Hz clock; and 5Ah's fixed level at 80h, in hundredths
// of a dBFS
#define BOOST_TOP 1670
#define LEVEL_TENTHS 912
#define FALL_TOP 25840UL
#define FIXED_80 -3630

// 20 log10(num / den) in thousandths of a dB, without floating point
static long db_milli(u16 num, u16 den) {
  // 20 log10(1 + k / 16)
  static const int tab[17] = {0,    527,  1023, 1493, 1938, 2362,
                              2766, 3152, 3522, 3876, 4217, 4545,
                              4861, 5166, 5460, 5745, 6021};
  u32 q;
  long r = 0;
  unsigned k, x;

  if (!num || !den)
    return -999999L;
  // num / den with 15 bits of fraction, then into 1 to 2, 6.021 dB an
  // octave
  q = ((u32)num << 15) / den;
  for (; q >= 0x10000UL; q >>= 1)
    r += 6021;
  for (; q < 0x8000UL; q <<= 1)
    r -= 6021;
  x = (unsigned)(q - 0x8000UL);
  k = x >> 11;
  x &= 0x7FF;
  return r + tab[k] + ((long)(tab[k + 1] - tab[k]) * (long)x + 1024) / 2048;
}

// hundredths as text with one decimal, or two under 10 if fine is set
static void put_hundredths(char *out, long v, int sign, int fine) {
  unsigned long a = (unsigned long)(v < 0 ? -v : v);
  int two = fine && a < 995UL;
  unsigned long r = two ? a : (a + 5) / 10; // hundredths, or tenths
  const char *s = v < 0 && r ? "-" : sign ? "+" : "";

  if (two)
    sprintf(out, "%s%lu.%02lu", s, r / 100, r % 100);
  else
    sprintf(out, "%s%lu.%lu", s, r / 10, r % 10);
}

// the copy's gain with the counter at c against FCh, hundredths of a dB:
// the attenuator's sections that c's clear bits switch in, as measured on
// the Armada's card (docs/S3DMEASURE.md)
static long sections(unsigned c) {
  static const int sect[8] = {19, 39, 76, 152, 303, 600, 1197, 2467};
  long db = 19 + 39; // FCh's two clear bits
  int i;

  for (i = 0; i < 8; i++)
    if (!(c >> i & 1))
      db -= sect[i];
  return db;
}

int cat_unit(const struct ess_field *f, u8 raw, char *buf, unsigned size) {
  char tmp[32];
  u8 v = cat_get(f, raw);
  unsigned long n = (raw & 0x0F) + 1UL, h = (raw >> 4) + 1UL;

  switch (f->fmt) {
  case FMT_3D_BOOST:
    // 52h sets the counter's full value, 4 times its own
    put_hundredths(tmp, BOOST_TOP + sections(4U * v), 1, 0);
    strcat(tmp, " dB");
    break;
  case FMT_3D_GAIN:
    put_hundredths(tmp, BOOST_TOP + sections(v), 1, 0);
    strcat(tmp, " dB");
    break;
  case FMT_3D_LEVEL:
    if (!v) {
      strcpy(tmp, "none");
      break;
    }
    strcpy(tmp, "M ");
    put_hundredths(tmp + 2, db_milli((u16)(v * 10), LEVEL_TENTHS) / 10, 1, 0);
    strcat(tmp, " dB");
    break;
  case FMT_3D_FALL:
    put_hundredths(tmp, (long)((FALL_TOP + n / 2) / n), 0, 1);
    strcat(tmp, " dB/s");
    break;
  case FMT_3D_RISE:
    put_hundredths(tmp, (long)((FALL_TOP + n * h / 2) / (n * h)), 0, 1);
    strcat(tmp, " dB/s");
    break;
  case FMT_3D_FIXED:
    if (!v) {
      strcpy(tmp, "none");
      break;
    }
    put_hundredths(tmp, FIXED_80 + db_milli(v, 0x80) / 10, 1, 0);
    strcat(tmp, " dBFS");
    break;
  default:
    if (size)
      buf[0] = 0;
    return 0;
  }
  strncpy(buf, tmp, size - 1);
  buf[size - 1] = 0;
  return 1;
}

void cat_format(const struct ess_field *f, u8 raw, char *buf, unsigned size) {
  char tmp[64];
  u8 v = cat_get(f, raw);
  const char *text;

  if (cat_unit(f, raw, tmp, sizeof(tmp))) {
    // and the value itself, as for the rates
    sprintf(tmp + strlen(tmp), f->kind == K_HEX ? " (%02Xh)" : " (%u)", v);
    strncpy(buf, tmp, size - 1);
    buf[size - 1] = 0;
    return;
  }
  switch (f->fmt) {
  case FMT_RATE_A1:
    sprintf(tmp, "%lu Hz (%02Xh)", (unsigned long)cat_rate_a1(v), v);
    break;
  case FMT_RATE_70:
    sprintf(tmp, "%lu Hz (%02Xh)", (unsigned long)cat_rate_70(v), v);
    break;
  case FMT_FILTER:
    sprintf(tmp, "%lu Hz (%02Xh)", (unsigned long)cat_filter(v), v);
    break;
  case FMT_ADCOFF:
    sprintf(tmp, "%+d (%02Xh)", cat_adc_offset(v), v);
    break;
  default:
    switch (f->kind) {
    case K_BOOL:
      strcpy(tmp, v ? "on" : "off");
      break;
    case K_ENUM:
      text = cat_enum_text(f->enum_id, v);
      if (text)
        sprintf(tmp, "%s", text);
      else
        sprintf(tmp, "%u", v);
      break;
    case K_SMAG:
      sprintf(tmp, "%+d", cat_smag(f, v));
      break;
    case K_HEX:
      sprintf(tmp, "%02Xh", v);
      break;
    default:
      if (f->width == 1)
        strcpy(tmp, v ? "1" : "0");
      else
        sprintf(tmp, "%u / %u", v, cat_max(f));
    }
  }
  strncpy(buf, tmp, size - 1);
  buf[size - 1] = 0;
}

static int nocase_eq(const char *a, const char *b) {
  while (*a && *b) {
    char x = *a++, y = *b++;
    if (x >= 'A' && x <= 'Z')
      x = (char)(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z')
      y = (char)(y - 'A' + 'a');
    if (x != y)
      return 0;
  }
  return *a == *b;
}

int cat_parse(const struct ess_field *f, const char *text, u8 *value) {
  char *end;
  long n;
  unsigned i, len;

  while (*text == ' ')
    text++;
  if (f->kind == K_ENUM)
    for (i = 0; i < ess_enumv_count; i++)
      if (ess_enumvs[i].enum_id == f->enum_id &&
          nocase_eq(ess_enumvs[i].text, text)) {
        *value = ess_enumvs[i].value;
        return 0;
      }
  if (f->kind == K_BOOL) {
    if (nocase_eq(text, "on") || nocase_eq(text, "true")) {
      *value = 1;
      return 0;
    }
    if (nocase_eq(text, "off") || nocase_eq(text, "false")) {
      *value = 0;
      return 0;
    }
  }
  len = strlen(text);
  while (len && text[len - 1] == ' ')
    len--;
  if (!len)
    return -1;
  if (text[len - 1] == 'h' || text[len - 1] == 'H') {
    n = strtol(text, &end, 16); // "0Ch", not a bare "h"
    if (end == text || end != text + len - 1)
      return -1;
  } else {
    n = strtol(text, &end, 0); // "12", "0x0c", "-3"
    if (end != text + len)
      return -1;
  }
  if (f->kind == K_SMAG) {
    // signed values from -2^(w-1) to 2^(w-1)-1
    int lim = 1 << (f->width - 1);
    if (n < -lim || n >= lim)
      return -1;
    *value = cat_smag_code(f, (int)n);
    return 0;
  }
  if (n < 0 || n > cat_max(f))
    return -1;
  *value = (u8)n;
  return 0;
}

// keys that fields had before, which old profiles still use
static const struct {
  const char *key;
  int f;
} old_keys[] = {{"fx.3d.mono", F_3D_MONITOR}};

int cat_find_key(const char *key) {
  int i;
  for (i = 0; i < F_COUNT; i++)
    if (strcmp(ess_fields[i].key, key) == 0)
      return i;
  for (i = 0; i < (int)(sizeof(old_keys) / sizeof(old_keys[0])); i++)
    if (strcmp(old_keys[i].key, key) == 0)
      return old_keys[i].f;
  return -1;
}

int cat_writable(const struct ess_field *f, int expert) {
  if (f->tier == T_RO || f->kind == K_RO)
    return 0;
  if (f->tier == T_EXPERT)
    return expert;
  return 1;
}
