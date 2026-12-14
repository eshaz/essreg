/*
 * ess3d's chip on Linux, see lnxchip.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "esshw.h"
#include "lnxchip.h"

// the register hwdep, as the driver's linux/es1869/uapi/es1869.h has it
struct es1869_reg {
  uint8_t bank; // 0: the mixer, Audio_Base+4/+5
  uint8_t ldn;
  uint8_t reg;
  uint8_t flags;
  uint8_t value;
  uint8_t pad[3];
};
#define ES1869_IOCTL_READ _IOWR('H', 0x62, struct es1869_reg)
#define ES1869_IOCTL_WRITE _IOW('H', 0x63, struct es1869_reg)
#define HWDEP_REGS 2 // hwdep 2, "ES1869 regs"

// a burst of the 3-D processor's output, as ES1869.VXD's function 0410
// gives it: the driver's ES1869_IOCTL_S3D_BURST, which a driver without it
// answers with ENOTTY
struct es1869_s3d_burst {
  uint64_t buf;   // a pointer to 4 * count bytes
  uint16_t count; // ES1869_S3D_BURST_MAX at most
  uint8_t flags;  // ES1869_S3D_BURST_PACED
  uint8_t pad;
  uint16_t late; // out: the samples read without their edge
  uint16_t pad2;
};
#define ES1869_S3D_BURST_MAX 256
#define ES1869_S3D_BURST_PACED 0x01
#define ES1869_IOCTL_S3D_BURST _IOWR('H', 0x66, struct es1869_s3d_burst)

// the 3-D controls
enum {
  C_SWITCH,     // 50h bit 3, with bit 2 through the driver's hook
  C_MONITOR,    // 50h bit 1, which the driver calls its Mono Switch
  C_LIMIT,      // 50h bit 0
  C_LEVEL,      // 52h bits 5:0
  C_RISE_LEVEL, // 54h
  C_FALL_LEVEL, // 56h
  C_RISE_SPEED, // 58h bits 7:4
  C_FALL_SPEED, // 58h bits 3:0
  C_FIXED,      // 5Ah
  C_COUNT
};

static const struct {
  snd_ctl_elem_iface_t iface;
  const char *name;
  int boolean;
} names[C_COUNT] = {
    {SND_CTL_ELEM_IFACE_MIXER, "3D Control - Switch", 1},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Mono Switch", 1},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Switch", 1},
    {SND_CTL_ELEM_IFACE_MIXER, "3D Control - Level", 0},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Rise Level", 0},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Fall Level", 0},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Rise Speed", 0},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Fall Speed", 0},
    {SND_CTL_ELEM_IFACE_CARD, "3D Control - Limit Fixed Level", 0}};

static snd_ctl_t *ctl;
static unsigned numid[C_COUNT];
static int hw = -1;

static int hw_io(int write, u8 reg, u8 *value) {
  struct es1869_reg r;

  memset(&r, 0, sizeof(r));
  r.reg = reg;
  r.value = *value;
  if (ioctl(hw, write ? ES1869_IOCTL_WRITE : ES1869_IOCTL_READ, &r) < 0)
    return -errno;
  *value = r.value;
  return 0;
}

int lnx_open(const char *card) {
  snd_ctl_elem_id_t *id;
  snd_ctl_elem_info_t *info;
  char name[64];
  int i, err, idx;
  u8 v = 0;

  snprintf(name, sizeof(name), "hw:%s", card);
  err = snd_ctl_open(&ctl, name, SND_CTL_NONBLOCK);
  if (err < 0) {
    ctl = 0;
    return err;
  }
  snd_ctl_elem_id_alloca(&id);
  snd_ctl_elem_info_alloca(&info);
  for (i = 0; i < C_COUNT; i++) {
    snd_ctl_elem_id_clear(id);
    snd_ctl_elem_id_set_interface(id, names[i].iface);
    snd_ctl_elem_id_set_name(id, names[i].name);
    snd_ctl_elem_info_set_id(info, id);
    err = snd_ctl_elem_info(ctl, info);
    if (err < 0) {
      // not snd-es1869, or a driver without the 3-D controls
      lnx_close();
      return -ENOENT;
    }
    numid[i] = snd_ctl_elem_info_get_numid(info);
  }
  snd_ctl_subscribe_events(ctl, 1);
  idx = snd_card_get_index(card);
  if (idx >= 0) {
    snprintf(name, sizeof(name), "/dev/snd/hwC%dD%d", idx, HWDEP_REGS);
    hw = open(name, O_RDWR | O_CLOEXEC);
    if (hw < 0)
      hw = open(name, O_RDONLY | O_CLOEXEC);
    // the register hwdep answers a read of 50h; another hwdep doesn't
    if (hw >= 0 && hw_io(0, 0x50, &v) < 0) {
      close(hw);
      hw = -1;
    }
  }
  return 0;
}

void lnx_close(void) {
  if (hw >= 0)
    close(hw);
  hw = -1;
  if (ctl)
    snd_ctl_close(ctl);
  ctl = 0;
}

int lnx_live(void) { return hw >= 0; }

int lnx_stream(u8 *raw, unsigned n, int pace, unsigned *late) {
  struct es1869_s3d_burst s;

  if (hw < 0)
    return -ENODEV;
  memset(&s, 0, sizeof(s));
  s.buf = (uint64_t)(uintptr_t)raw;
  s.count = (uint16_t)n;
  s.flags = pace ? ES1869_S3D_BURST_PACED : 0;
  if (ioctl(hw, ES1869_IOCTL_S3D_BURST, &s) < 0)
    return -errno;
  if (late)
    *late = s.late;
  return (int)n;
}

static int ctl_get(int c, long *v) {
  snd_ctl_elem_value_t *val;
  int err;

  snd_ctl_elem_value_alloca(&val);
  snd_ctl_elem_value_set_numid(val, numid[c]);
  err = snd_ctl_elem_read(ctl, val);
  if (err < 0)
    return err;
  *v = names[c].boolean ? snd_ctl_elem_value_get_boolean(val, 0)
                        : snd_ctl_elem_value_get_integer(val, 0);
  return 0;
}

static int ctl_set(int c, long v) {
  snd_ctl_elem_value_t *val;
  int err;

  snd_ctl_elem_value_alloca(&val);
  snd_ctl_elem_value_set_numid(val, numid[c]);
  if (names[c].boolean)
    snd_ctl_elem_value_set_boolean(val, 0, v != 0);
  else
    snd_ctl_elem_value_set_integer(val, 0, v);
  err = snd_ctl_elem_write(ctl, val);
  return err < 0 ? err : 0;
}

// 50h-5Ah as the controls have them
static int from_ctls(u8 reg) {
  long a, b, c;
  int err;

  switch (reg) {
  case 0x50:
    if ((err = ctl_get(C_SWITCH, &a)) < 0 ||
        (err = ctl_get(C_MONITOR, &b)) < 0 || (err = ctl_get(C_LIMIT, &c)) < 0)
      return err;
    // the driver keeps the effect out of reset, on or off
    return (a ? 0x0C : 0x04) | (b ? 2 : 0) | (c ? 1 : 0);
  case 0x52:
    err = ctl_get(C_LEVEL, &a);
    return err < 0 ? err : (int)(a & 0x3F);
  case 0x54:
    err = ctl_get(C_RISE_LEVEL, &a);
    return err < 0 ? err : (int)(a & 0xFF);
  case 0x56:
    err = ctl_get(C_FALL_LEVEL, &a);
    return err < 0 ? err : (int)(a & 0xFF);
  case 0x58:
    if ((err = ctl_get(C_RISE_SPEED, &a)) < 0 ||
        (err = ctl_get(C_FALL_SPEED, &b)) < 0)
      return err;
    return (int)((a & 15) << 4 | (b & 15));
  case 0x5A:
    err = ctl_get(C_FIXED, &a);
    return err < 0 ? err : (int)(a & 0xFF);
  }
  return -ENODATA;
}

int lnx_read(u8 reg) {
  u8 v = 0;
  int err;

  if (!ctl)
    return -ENODEV;
  if (reg == 0x40)
    return -EPERM;
  if (hw >= 0) {
    err = hw_io(0, reg, &v);
    return err < 0 ? err : v;
  }
  return from_ctls(reg);
}

// the controls of the bits of 50h that change
static int write_50(u8 value) {
  int cur = lnx_read(0x50), err = 0;
  u8 diff;

  if (cur < 0)
    return cur;
  diff = (u8)(cur ^ value);
  if (diff & 0x04) {
    // the reset bit has no control
    if (hw < 0)
      return -EPERM;
    return hw_io(1, 0x50, &value);
  }
  if (diff & 0x08)
    err = ctl_set(C_SWITCH, value & 0x08);
  if (!err && (diff & 0x02))
    err = ctl_set(C_MONITOR, value & 0x02);
  if (!err && (diff & 0x01))
    err = ctl_set(C_LIMIT, value & 0x01);
  return err;
}

int lnx_write(u8 reg, u8 value) {
  int cur, err = 0;

  if (!ctl)
    return -ENODEV;
  switch (reg) {
  case 0x50:
    return write_50(value);
  case 0x52:
    return ctl_set(C_LEVEL, value & 0x3F);
  case 0x54:
    return ctl_set(C_RISE_LEVEL, value);
  case 0x56:
    return ctl_set(C_FALL_LEVEL, value);
  case 0x58:
    cur = lnx_read(0x58);
    if (cur < 0 || ((cur ^ value) & 0xF0))
      err = ctl_set(C_RISE_SPEED, value >> 4);
    if (!err && (cur < 0 || ((cur ^ value) & 0x0F)))
      err = ctl_set(C_FALL_SPEED, value & 15);
    return err;
  case 0x5A:
    return ctl_set(C_FIXED, value);
  }
  if (hw < 0 || reg == 0x40)
    return -EPERM;
  return hw_io(1, reg, &value);
}

int lnx_pollfds(struct pollfd *pfd, int max) {
  int n;

  if (!ctl || max <= 0)
    return 0;
  n = snd_ctl_poll_descriptors(ctl, pfd, (unsigned)max);
  return n < 0 ? 0 : n;
}

int lnx_events(void) {
  snd_ctl_event_t *ev;
  unsigned id;
  int i, changed = 0;

  if (!ctl)
    return 0;
  snd_ctl_event_alloca(&ev);
  while (snd_ctl_read(ctl, ev) > 0) {
    if (snd_ctl_event_get_type(ev) != SND_CTL_EVENT_ELEM)
      continue;
    id = snd_ctl_event_elem_get_numid(ev);
    for (i = 0; i < C_COUNT; i++)
      if (numid[i] == id)
        changed = 1;
  }
  return changed;
}

const char *lnx_strerror(int err) { return snd_strerror(err); }

int lnx_ext_call(u16 fn, u8 bl, u8 bh, u8 al, u8 *result) {
  static int told;
  int v;

  (void)al;
  if (!ctl)
    return ESSHW_ENODEV;
  switch (fn) {
  case ESSX_MIXER_READ:
    v = lnx_read(bl);
    if (v < 0)
      return v == -ENODATA ? ESSHW_EPARAM : ESSHW_EFAIL;
    *result = (u8)v;
    return 0;
  case ESSX_MIXER_WRITE:
    v = lnx_write(bl, bh);
    if (v == -EPERM && !told) {
      told = 1;
      fprintf(stderr,
              "ess3d: mixer %02Xh needs the driver's regs_write "
              "parameter and root\n",
              bl);
    }
    return v < 0 ? ESSHW_EFAIL : 0;
  }
  return ESSHW_EPARAM;
}
