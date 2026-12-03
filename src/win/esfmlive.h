/*
 * Replaces the FM patch bank of the running ESFM.DRV.
 *
 * Notes:
 *
 *
 * ESFM.DRV copies its patch bank (resource type 256, ID 1234)
 * into a global
 * memory block when it is enabled, and plays
 * every MIDI program from that
 * block. essctl copies a bank
 * file over the block, growing it when needed,
 * so the new
 * sounds play from the next note on until the driver is
 *
 * disabled or Windows restarts.
 *
 * The original bank is restored from the
 * driver's own
 * resource. See docs/ESFM_BANK.md.
 *
 * (c) 2026 Ethan Halsall
 * <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef ESFMLIVE_H
#define ESFMLIVE_H

#include "esstypes.h"

struct esfm_status {
  int loaded;     // ESFM.DRV is loaded
  int known;      // the driver is the build essctl knows how to patch
  u32 bank_size;  // size of the bank block in memory
  char path[144]; // file name of the driver
  char why[96];   // why it cannot be patched
};

void esfm_get_status(struct esfm_status *st);

// 0 on success, the result message goes to msg
// with the fixed ESFM.DRV (build/ESFM.DRV) a load also names the file in
// SYSTEM.INI [ESFM.DRV] Bank=, so the driver keeps playing it, and a
// restore removes the setting
int esfm_live_load(const char *path, char *msg, unsigned size);
int esfm_live_restore(char *msg, unsigned size);

// where the fixed ESFM.DRV finds its bank file
#define ESFM_INI_FILE "SYSTEM.INI"
#define ESFM_INI_SECTION "ESFM.DRV"
#define ESFM_INI_KEY "Bank"

// last bank loaded in this session ("" if none)
extern char esfm_last_bank[144];

// 1 once this session loaded or restored a bank, so a saved profile's
// [ESFM] section follows esfm_last_bank instead of the old file's
extern int esfm_bank_touched;

// voices and state of the running driver, for the ESFM page and the
// stress test (see docs/ESFM_MIDI.md)
#define ESFM_VOICES 18

// fixed driver 8 and up: a device's counts of its session, what a program
// sent the device since it opened it and what the driver answered
// (src/esfm/esfmfix.asm, fix_count); they stay after the close until the
// next open
struct esfm_session {
  u32 msgs;     // MODM_DATA
  u32 notes;    // of them notes on, 9xh with a velocity
  u32 longs;    // MODM_LONGDATA
  u32 first_at; // msgs when the first answer with an error came
  u32 last;     // the last MODM_DATA's message
  u16 resets;   // MODM_RESET
  u16 refused;  // answers with an error, up to FFFFh
  u16 first;    // the first of those errors
  u16 opens;    // MODM_OPEN taken since the driver started
  u16 closes;   // MODM_CLOSE taken
  u16 open;     // 1 while a session runs
};

struct esfm_voice {
  u8 flags;   // 1 keyed on, 2 keyed off, 4 note off held by the pedal,
              // 8 second voice of a patch
  u8 channel; // 0-15
  u8 note;
  u8 chip; // key on read back from the chip (0 or 1), 0xFF if not read
  u32 age; // note ons since this voice was keyed on
};

struct esfm_diag {
  int device;    // the driver has an ES1869 device
  int open;      // a program has the MIDI device open
  int suspended; // power suspend
  u16 fm_port;
  struct esfm_voice v[ESFM_VOICES];
  int chip_read; // v[].chip was read from the chip
  int fixed;     // the driver has the stuck note fix (build/ESFM.DRV)
  u32 queued;    // fixed driver, messages that came while it was busy
  u32 overflow;  // fixed driver, messages refused with a full queue
  u16 maxdepth;
  u16 purged;
  u16 version;     // fixed driver: 2 has the bank file
  u16 file_state;  // ESFM_FILE_* below
  u16 file_used;   // the bank that plays came from the file
  u16 file_size;   // bytes of that bank
  u16 file_loads;  // times the driver loaded the file
  u16 file_checks; // times it checked the file (at MODM_OPEN)
  u16 file_date;   // DOS date and time of the file it read last
  u16 file_time;
  char file[128]; // Bank= from SYSTEM.INI
  u16 opts;       // fixed driver 4 and up: ESFM_OPT_*, the changes on
  int opl3;       // fixed driver 5 and up: the OPL3 device (device 1) is
                  // open, and the chip is its program's or in OPL3 mode
  // fixed driver 6 and up: the OPL3 device's bank file, Opl3Bank=, as the
  // file_* fields (no size: a GENMIDI lump's instruments have one)
  u16 opl3_state;
  u16 opl3_used;
  u16 opl3_loads;
  u16 opl3_checks;
  u16 opl3_date;
  u16 opl3_time;
  char opl3_file[128];
  // fixed driver 7 and up: Opl3Headroom in the chip's 0.75 dB steps, and
  // the notes of songs' base-level copies that MpcSongs left out
  u16 opl3_att;
  u16 mpc_drops;
  // fixed driver 8 and up: the ESFM device's (0) and the OPL3 device's (1)
  // counts of their sessions
  struct esfm_session dev[2];
  u16 opts2;    // fixed driver 9 and up: ESFM_OPT2_*, the changes on
  char why[96]; // why nothing could be read
};

// the fixed driver's SYSTEM.INI [ESFM.DRV] settings (src/esfm/esfmini.asm),
// 1 = the change is on
#define ESFM_OPT_QUEUE 0x0001    // QueueWhileBusy
#define ESFM_OPT_SILENCE 0x0002  // SilenceOnClose
#define ESFM_OPT_PEDAL 0x0004    // PedalRelease
#define ESFM_OPT_VIBRATO 0x0008  // Vibrato
#define ESFM_OPT_TUNING 0x0010   // Tuning
#define ESFM_OPT_CC121 0x0020    // ResetControllers
#define ESFM_OPT_LIVE_PAN 0x0040 // LivePan
#define ESFM_OPT_SYSEX 0x0080    // SysEx
#define ESFM_OPT_RUNNING 0x0100  // RunningStatus
#define ESFM_OPT_SQUARE 0x0200   // BetterSquareWave: the built-in bank
#define ESFM_OPT_SIDES 0x0400    // TrueSides: left on the left output
#define ESFM_OPT_OPL3 0x0800     // Opl3Device: device 1 on OPL3 mode
#define ESFM_OPT_OPL3_DRV 0x1000 // Opl3Device=2: device 1 is ESFMOPL3.DRV's
#define ESFM_OPT_SETTINGS 0x2000 // BankSettings: the box of the patch banks
#define ESFM_OPT_MPC 0x4000      // MpcSongs: a song's base-level copy left out
#define ESFM_OPT_READ 0x8000     // read from SYSTEM.INI (at DRV_ENABLE)
// and those that fix_opts has no room for, from version 9: Opl3Release,
// device 1's notes release at its close
#define ESFM_OPT2_RELEASE 0x0001

// file_state: what the last MODM_OPEN found
#define ESFM_FILE_NONE 0    // no bank file plays
#define ESFM_FILE_LOADED 1  // the file's bank plays
#define ESFM_FILE_MISSING 2 // the file can't be opened or read
#define ESFM_FILE_BAD 3     // the file isn't a patch bank
#define ESFM_FILE_NOMEM 4   // not enough memory for it

// read the driver's state, 0 on success
// read_chip also reads the key-on registers, only while a program has the
// device open so that Windows owns FM, and not while the OPL3 device is
// open, whose program writes the chip itself and whose OPL3 registers
// native mode's reads would write
int esfm_diag_read(struct esfm_diag *d, int read_chip);

// the state as text with lines ended by nl, rc is what esfm_diag_read
// returned
// a voice keyed on in the chip that the driver thinks is free, or keyed on
// with no note playing, is a stuck note
void esfm_diag_text(const struct esfm_diag *d, int rc, const char *nl,
                    char *buf, unsigned size);

// a device's session as one line, without its end, into buf: name, its
// opens, and its last session's counts
void esfm_session_text(const struct esfm_session *s, const char *name,
                       char *buf, unsigned size);

#endif /* ESFMLIVE_H */
