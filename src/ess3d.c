/*
 * ess3d's command line and 3-D register changes, see ess3d.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ess3d.h"
#include "esscat.h"
#include "essio.h"
#include "s3dmeas.h"

int ess3d_level_max(void) { return cat_max(&ess_fields[F_3D_LEVEL]); }

// --- the Spatializer registers ---------------------------------------------

static int reg_fields[ESS3D_MAX_REGS];
static int nregs = -1;

// what ESS's driver writes when Windows starts (docs/DRIVER_CONFIG.md)
static const u8 driver_regs[][2] = {
    {0x54, 0x8F}, {0x56, 0x95}, {0x58, 0x94}, {0x5A, 0x80}};

int ess3d_regs(void) {
  int f;

  if (nregs < 0) {
    nregs = 0;
    for (f = 0; f < F_COUNT && nregs < ESS3D_MAX_REGS; f++)
      if (!strncmp(ess_fields[f].key, "fx.3d.", 6) && f != F_3D_EN &&
          f != F_3D_RUN && f != F_3D_MONITOR && f != F_3D_LIMIT &&
          f != F_3D_LEVEL && ess_fields[f].tier != T_RO)
        reg_fields[nregs++] = f;
  }
  return nregs;
}

int ess3d_reg_field(int i) { return i < ess3d_regs() ? reg_fields[i] : -1; }

int ess3d_reg_addr(int i) {
  return i < ess3d_regs() ? ess_regs[ess_fields[reg_fields[i]].reg].addr : -1;
}

int ess3d_reg_default(int i) {
  unsigned j;

  if (i >= ess3d_regs())
    return -1;
  for (j = 0; j < sizeof(driver_regs) / sizeof(driver_regs[0]); j++)
    if (driver_regs[j][0] == ess3d_reg_addr(i))
      return cat_get(&ess_fields[reg_fields[i]], driver_regs[j][1]);
  return -1;
}

// the bits of the register at addr that its fields cover, 0 if it isn't
// a Spatializer register
static u8 reg_bits(unsigned long addr) {
  u8 bits = 0;
  int i;

  for (i = 0; i < ess3d_regs(); i++)
    if ((unsigned long)ess3d_reg_addr(i) == addr)
      bits |= cat_mask(&ess_fields[reg_fields[i]]);
  return bits;
}

int ess3d_reg_byte(const struct ess3d_state *s, int i) {
  const struct ess_field *f;
  int j, raw = 0;

  for (j = 0; j < ess3d_regs(); j++)
    if (ess3d_reg_addr(j) == ess3d_reg_addr(i)) {
      f = &ess_fields[reg_fields[j]];
      raw = cat_set(f, (u8)raw, s->reg[j]);
    }
  return raw;
}

// --- command line ---------------------------------------------------------

static int is_space(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static int is_letter(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

// next word of the command line (quoted text is one word), 0 at the end
static const char *next_word(const char *p, char *out, unsigned size) {
  unsigned n = 0;
  int quoted = 0;

  while (is_space(*p))
    p++;
  if (!*p)
    return 0;
  while (*p && (quoted || !is_space(*p))) {
    if (*p == '"')
      quoted = !quoted;
    else if (n + 1 < size)
      out[n++] = *p;
    p++;
  }
  out[n] = 0;
  return p;
}

static void lower(char *w) {
  for (; *w; w++)
    if (*w >= 'A' && *w <= 'Z')
      *w = (char)(*w - 'A' + 'a');
}

// keep the first problem, the rest of the line is still read so /q and
// /log= count wherever they are
static void fail(struct ess3d_cmd *c, const char *fmt, const char *word) {
  if (!c->err[0])
    sprintf(c->err, fmt, word);
}

// a level: "40", "+4", "-4", "50%" or "+10%", with the sign character in
// *sign (0, '+' or '-')
// returns the number of steps (percentages of 63, rounded), or -1
static int level_word(const char *w, char *sign) {
  unsigned long n = 0;
  int digits = 0;

  *sign = 0;
  if (*w == '+' || *w == '-')
    *sign = *w++;
  while (*w >= '0' && *w <= '9' && digits < 4) {
    n = n * 10 + (unsigned)(*w++ - '0');
    digits++;
  }
  if (!digits)
    return -1;
  if (*w == '%') {
    w++;
    if (n > 100)
      return -1;
    n = (n * (unsigned)ess3d_level_max() + 50) / 100;
  } else if (n > (unsigned)ess3d_level_max()) {
    return -1;
  }
  return *w ? -1 : (int)n;
}

static void bad_level(struct ess3d_cmd *c, const char *cmd, const char *arg) {
  char text[32];

  if (*arg)
    sprintf(text, "%s %.20s", cmd, arg);
  else
    strcpy(text, cmd);
  fail(c, "%.20s: the level is 0 to 63, or 0%% to 100%%", text);
}

// a switch, without its / or -
static void switch_word(char *w, struct ess3d_cmd *c) {
  char *arg = strchr(w, '=');
  char *end;
  unsigned long v;

  if (arg)
    *arg++ = 0;
  lower(w);
  if (!arg && !strcmp(w, "q")) {
    c->quiet = 1;
  } else if (!arg && !strcmp(w, "sim")) {
    c->sim = 1;
  } else if (!arg && !strcmp(w, "novxd")) {
    c->novxd = 1;
  } else if (arg && (!strcmp(w, "base") || !strcmp(w, "cfg"))) {
    v = strtoul(arg, &end, 16);
    if (!*arg || *end || v > 0xFFFF)
      fail(c, "/%.8s= needs a port in hex", w);
    else if (w[0] == 'b')
      c->audio_base = (u16)v;
    else
      c->config_base = (u16)v;
  } else if (arg && !strcmp(w, "out")) {
    if (!*arg)
      fail(c, "/out= needs a file name", "");
    strncpy(c->out, arg, sizeof(c->out) - 1);
    c->out[sizeof(c->out) - 1] = 0;
  } else if (arg && !strcmp(w, "log")) {
    if (!*arg)
      fail(c, "/log= needs a file name", "");
    strncpy(c->log, arg, sizeof(c->log) - 1);
    c->log[sizeof(c->log) - 1] = 0;
  } else if (arg && !strcmp(w, "shot")) {
    if (!*arg)
      fail(c, "/shot= needs a file name", "");
    strncpy(c->shot, arg, sizeof(c->shot) - 1);
    c->shot[sizeof(c->shot) - 1] = 0;
  } else if (arg && !strcmp(w, "t")) {
    v = strtoul(arg, &end, 10);
    if (!*arg || *end || v < 100 || v > 60000)
      fail(c, "/t= is the display time, 100 to 60000 ms", "");
    else
      c->time_ms = (u16)v;
  } else {
    fail(c, "unknown or bad option: /%.40s", w);
  }
}

// the register and value after "reg", in hex, into a
// returns 0, or -1 with the problem in c->err
static int reg_word(const char **p, struct ess3d_cmd *c,
                    struct ess3d_action *a) {
  char w[2][32], *end;
  unsigned long v[2];
  const char *after;
  int i;

  for (i = 0; i < 2; i++) {
    after = next_word(*p, w[i], sizeof(w[i]));
    if (!after) {
      fail(c, "reg needs a register and a value in hex, like reg 54 8F", "");
      return -1;
    }
    *p = after;
    lower(w[i]);
    v[i] = strtoul(w[i], &end, 16);
    if (*end == 'h')
      end++;
    if (!w[i][0] || *end || v[i] > 0xFF) {
      fail(c, "reg: %.20s is not a hex number from 0 to FF", w[i]);
      return -1;
    }
  }
  if (!reg_bits(v[0])) {
    fail(c, "reg: %.20s is not a Spatializer register", w[0]);
    return -1;
  }
  if (v[1] & ~reg_bits(v[0])) {
    fail(c, "reg: %.20s is too large for the register", w[1]);
    return -1;
  }
  a->op = ESS3D_REG;
  a->reg = (u8)v[0];
  a->value = (u8)v[1];
  return 0;
}

int ess3d_parse(const char *line, struct ess3d_cmd *c) {
  char word[128], arg[128];
  const char *p = line;
  const char *after;
  struct ess3d_action spare;
  struct ess3d_action *a;
  char sign, *end;
  int n;

  memset(c, 0, sizeof(*c));
  c->time_ms = ESS3D_TIME;
  while ((p = next_word(p, word, sizeof(word))) != 0) {
    // "-4" is a level, "-q" a switch
    if (word[0] == '/' || (word[0] == '-' && is_letter(word[1]))) {
      switch_word(word + 1, c);
      continue;
    }
    lower(word);
    a = c->nact < ESS3D_MAX_ACTIONS ? &c->act[c->nact] : &spare;
    if (!strcmp(word, "on")) {
      a->op = ESS3D_ON;
    } else if (!strcmp(word, "off")) {
      a->op = ESS3D_OFF;
    } else if (!strcmp(word, "toggle")) {
      a->op = ESS3D_TOGGLE;
    } else if (!strcmp(word, "hold")) {
      a->op = ESS3D_HOLD;
    } else if (!strcmp(word, "reset")) {
      a->op = ESS3D_RESET;
    } else if (!strcmp(word, "show")) {
      a->op = ESS3D_SHOW;
    } else if (!strcmp(word, "defaults")) {
      a->op = ESS3D_DEFAULTS;
    } else if (!strcmp(word, "tray")) {
      c->tray = 1;
      continue;
    } else if (!strcmp(word, "exit")) {
      c->exit = 1;
      continue;
    } else if (!strcmp(word, "measure")) {
      // the plan is optional: quick, limit, window, chirp, or a register
      c->measure = 1;
      c->plan = S3D_PLAN_FULL;
      after = next_word(p, arg, sizeof(arg));
      if (after) {
        lower(arg);
        n = (int)strtoul(arg, &end, 16);
        if (*end == 'h')
          end++;
        if (!strcmp(arg, "quick")) {
          c->plan = S3D_PLAN_QUICK;
          p = after;
        } else if (!strcmp(arg, "limit")) {
          c->plan = S3D_PLAN_LIMIT;
          p = after;
        } else if (!strcmp(arg, "window")) {
          c->plan = S3D_PLAN_WINDOW;
          p = after;
        } else if (!strcmp(arg, "chirp")) {
          c->plan = S3D_PLAN_CHIRP;
          p = after;
        } else if (arg[0] && !*end &&
                   (n == 0x54 || n == 0x56 || n == 0x58 || n == 0x5A)) {
          c->plan = S3D_PLAN_REG;
          c->plan_reg = (u8)n;
          p = after;
        }
      }
      continue;
    } else if (!strcmp(word, "limit") || !strcmp(word, "monitor") ||
               !strcmp(word, "mono") || !strcmp(word, "model")) {
      // an undocumented bit: on, off or toggle; mono and model are the
      // monitor's old names
      after = next_word(p, arg, sizeof(arg));
      if (after)
        lower(arg);
      if (!after ||
          (strcmp(arg, "on") && strcmp(arg, "off") && strcmp(arg, "toggle"))) {
        fail(c, "%.40s needs on, off or toggle", word);
        if (after)
          p = after;
        continue;
      }
      p = after;
      a->op = word[0] == 'l' ? ESS3D_LIMIT : ESS3D_MONITOR;
      a->arg = (s8)(arg[1] == 'n' ? 1 : arg[1] == 'f' ? 0 : 2);
    } else if (!strcmp(word, "reg")) {
      // reg XX YY, both in hex
      if (reg_word(&p, c, a) < 0)
        continue;
    } else if (!strcmp(word, "level")) {
      // absolute, or relative with a sign
      after = next_word(p, arg, sizeof(arg));
      if (!after) {
        bad_level(c, word, "");
        continue;
      }
      p = after;
      if ((n = level_word(arg, &sign)) < 0) {
        bad_level(c, word, arg);
        continue;
      }
      a->op = sign ? ESS3D_ADD : ESS3D_LEVEL;
      a->arg = (s8)(sign == '-' ? -n : n);
    } else if (!strcmp(word, "up") || !strcmp(word, "down")) {
      // the number of steps is optional, a word starting with a digit is it
      n = ESS3D_STEP;
      after = next_word(p, arg, sizeof(arg));
      if (after && arg[0] >= '0' && arg[0] <= '9') {
        p = after;
        if ((n = level_word(arg, &sign)) < 0) {
          bad_level(c, word, arg);
          continue;
        }
      }
      a->op = ESS3D_ADD;
      a->arg = (s8)(word[0] == 'd' ? -n : n);
    } else {
      fail(c, "unknown command: %.40s", word);
      continue;
    }
    if (a == &spare)
      fail(c, "too many commands", "");
    else
      c->nact++;
  }
  if (c->measure && (c->nact || c->tray || c->exit))
    fail(c, "measure goes alone, without other commands", "");
  // the shot draws the setting after the commands, and ends
  if (c->shot[0] && (c->tray || c->exit || c->measure))
    fail(c, "/shot= goes without tray, exit or measure", "");
  if (!c->nact && !c->tray && !c->exit && !c->measure && !c->shot[0])
    fail(c, "no command", "");
  return c->err[0] ? -1 : 0;
}

// --- registers ------------------------------------------------------------

int ess3d_read(struct ess3d_state *s) {
  u8 raw;
  int i, err = ess_field_read(F_3D_EN, &s->enable, &raw);

  if (err < 0)
    return err;
  s->run = cat_get(&ess_fields[F_3D_RUN], raw);
  s->limit = cat_get(&ess_fields[F_3D_LIMIT], raw);
  s->monitor = cat_get(&ess_fields[F_3D_MONITOR], raw);
  err = ess_field_read(F_3D_LEVEL, &s->level, 0);
  for (i = 0; err == 0 && i < ess3d_regs(); i++)
    err = ess_field_read(reg_fields[i], &s->reg[i], 0);
  return err;
}

// write a field of the effect if it changes, *have is what the chip has
static int set(int field, u8 *have, u8 value) {
  int err;

  if (*have == value)
    return 0;
  err = ess_field_write(field, value, 0);
  if (err < 0)
    return err;
  *have = value;
  return 0;
}

// release from reset first, as the driver does (50h 04h, then 0Ch)
static int turn_on(struct ess3d_state *s) {
  int err = set(F_3D_RUN, &s->run, 1);

  return err < 0 ? err : set(F_3D_EN, &s->enable, 1);
}

// 0 then 1 on the reset bit, the enable bit stays
static int reset(struct ess3d_state *s) {
  u8 level;
  int err = ess_field_write(F_3D_RUN, 0, 0);

  if (err == 0)
    err = ess_field_write(F_3D_RUN, 1, 0);
  if (err < 0)
    return err;
  s->run = 1;
  // the data sheet only clears 52h at a hardware reset, put the level back
  // if the effect's reset cleared it anyway
  err = ess_field_read(F_3D_LEVEL, &level, 0);
  if (err < 0)
    return err;
  return level == s->level ? 0 : ess_field_write(F_3D_LEVEL, s->level, 0);
}

// what ESS's driver sets when Windows starts: 3-D on, level 63, no
// limit (its 3D Limit setting is 0 unless changed), mono off, and 54h-5Ah
static int defaults(struct ess3d_state *s) {
  int i, v, err = set(F_3D_LIMIT, &s->limit, 0);

  if (err == 0)
    err = set(F_3D_MONITOR, &s->monitor, 0);
  if (err == 0)
    err = turn_on(s);
  if (err == 0)
    err = set(F_3D_LEVEL, &s->level, (u8)ess3d_level_max());
  for (i = 0; err == 0 && i < ess3d_regs(); i++)
    if ((v = ess3d_reg_default(i)) >= 0)
      err = set(reg_fields[i], &s->reg[i], (u8)v);
  return err;
}

// the register at addr to value in one write, if a field of it changes;
// bits that no field covers keep what the chip has
static int set_reg(u8 addr, u8 value, struct ess3d_state *s) {
  const struct ess_field *f = 0;
  int i, raw, err, change = 0;

  for (i = 0; i < ess3d_regs(); i++)
    if (ess3d_reg_addr(i) == addr) {
      f = &ess_fields[reg_fields[i]];
      change |= s->reg[i] != cat_get(f, value);
    }
  if (!change)
    return 0;
  raw = ess_read(f->reg);
  if (raw < 0)
    return raw;
  err = ess_write(f->reg, (u8)((raw & ~reg_bits(addr)) | value));
  if (err < 0)
    return err;
  for (i = 0; i < ess3d_regs(); i++)
    if (ess3d_reg_addr(i) == addr)
      s->reg[i] = cat_get(&ess_fields[reg_fields[i]], value);
  return 0;
}

static int apply(const struct ess3d_action *a, struct ess3d_state *s) {
  int level;

  switch (a->op) {
  case ESS3D_ON:
    return turn_on(s);
  case ESS3D_OFF:
    return set(F_3D_EN, &s->enable, 0);
  case ESS3D_TOGGLE:
    // held in reset counts as off
    if (s->enable && s->run)
      return set(F_3D_EN, &s->enable, 0);
    return turn_on(s);
  case ESS3D_HOLD:
    return set(F_3D_RUN, &s->run, 0);
  case ESS3D_RESET:
    return reset(s);
  case ESS3D_LEVEL:
    return set(F_3D_LEVEL, &s->level, (u8)a->arg);
  case ESS3D_ADD:
    level = s->level + a->arg;
    if (level < 0)
      level = 0;
    if (level > ess3d_level_max())
      level = ess3d_level_max();
    return set(F_3D_LEVEL, &s->level, (u8)level);
  case ESS3D_LIMIT:
    return set(F_3D_LIMIT, &s->limit,
               (u8)(a->arg == 2 ? !s->limit : a->arg != 0));
  case ESS3D_MONITOR:
    return set(F_3D_MONITOR, &s->monitor,
               (u8)(a->arg == 2 ? !s->monitor : a->arg != 0));
  case ESS3D_REG:
    return set_reg(a->reg, a->value, s);
  case ESS3D_DEFAULTS:
    return defaults(s);
  }
  return 0;
}

int ess3d_run(const struct ess3d_cmd *c, struct ess3d_state *s) {
  struct ess3d_state want;
  int i, err;

  memset(&want, 0, sizeof(want));
  err = ess3d_read(&want);
  for (i = 0; err == 0 && i < c->nact; i++)
    err = apply(&c->act[i], &want);
  *s = want;
  if (err < 0)
    return err;
  err = ess3d_read(s);
  if (err < 0)
    return err;
  if (s->enable != want.enable || s->run != want.run ||
      s->level != want.level || s->limit != want.limit ||
      s->monitor != want.monitor || memcmp(s->reg, want.reg, sizeof(s->reg)))
    return ESS3D_MISMATCH;
  return 0;
}

int ess3d_set_level(struct ess3d_state *s, u8 level) {
  u8 got;
  int err = ess_field_write(F_3D_LEVEL, level, 0);

  if (err == 0)
    err = ess_field_read(F_3D_LEVEL, &got, 0);
  if (err < 0)
    return err;
  s->level = got;
  return got == level ? 0 : ESS3D_MISMATCH;
}

int ess3d_set_byte(struct ess3d_state *s, u8 addr, u8 value) {
  const struct ess_field *f = 0;
  u8 bits = reg_bits(addr);
  int i, raw = 0, err;

  for (i = 0; i < ess3d_regs(); i++)
    if (ess3d_reg_addr(i) == addr)
      f = &ess_fields[reg_fields[i]];
  if (!f || !cat_writable(f, 0))
    return -ESSIO_ETIER;
  // where the fields cover the whole register there is nothing to keep,
  // so nothing to read first: 58h's fall and rise go in one write
  if (bits != 0xFF) {
    raw = ess_read(f->reg);
    if (raw < 0)
      return raw;
  }
  err = ess_write(f->reg, (u8)((raw & ~bits) | (value & bits)));
  if (err < 0)
    return err;
  raw = ess_read(f->reg);
  if (raw < 0)
    return raw;
  for (i = 0; i < ess3d_regs(); i++)
    if (ess3d_reg_addr(i) == addr)
      s->reg[i] = cat_get(&ess_fields[reg_fields[i]], (u8)raw);
  return (raw ^ value) & bits ? ESS3D_MISMATCH : 0;
}

void ess3d_tmp_name(const char *path, char *out, unsigned size) {
  char *name = out, *s, *dot;

  strncpy(out, path, size - 5);
  out[size - 5] = 0;
  // a dot in a folder's name is no extension
  for (s = out; *s; s++)
    if (*s == '\\' || *s == '/' || *s == ':')
      name = s + 1;
  dot = strrchr(name, '.');
  if (dot)
    *dot = 0;
  strcat(out, ".$$$");
}

void ess3d_text(const struct ess3d_state *s, char *buf, unsigned size) {
  char tmp[64];

  sprintf(tmp, "3-D %s%s, level %u of %d%s%s", s->enable ? "on" : "off",
          s->enable && !s->run ? ", held in reset" : "", s->level,
          ess3d_level_max(), s->limit ? ", limit on" : "",
          s->monitor ? ", monitor on" : "");
  strncpy(buf, tmp, size - 1);
  buf[size - 1] = 0;
}
