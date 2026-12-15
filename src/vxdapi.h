/*
 * Calls into the V86/PM API of ES1869.VXD (device AUDDRV, ID 3B07h) from
 * 16-bit Windows. docs/VXD_API.md describes every function.
 *
 * Notes:
 *
 * Only functions without lasting side effects are wrapped, plus the DSP
 * acquire/release pair that brackets direct port access (see
 * vxd_dsp_begin). The callback, notification and PIO buffer functions
 * (0006, 0007, 0009, 000B, 0200, 0201) are left out on purpose: a callback
 * registered by an application would leave the driver calling into freed
 * code after the application exits.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef VXDAPI_H
#define VXDAPI_H

#include "esstypes.h"

#define VXD_AUDDRV_ID 0x3B07

#ifdef ESS_HOST
#define VXD_CALL
#else
#define VXD_CALL __far __cdecl
#endif

// register image passed to the thunk, src/win/vxdcall.asm fixes its layout
typedef struct {
  u32 eax, ebx, ecx, edx, esi, edi; // offsets 0, 4, 8, 12, 16, 20
  u16 es;                           // 24
  u16 flags;                        // 26, FLAGS after the call
#ifdef ESS_HOST
  void *host_buf; // ES:BX or ES:DI for the test double
#endif
} vxd_regs;

// in src/win/vxdcall.asm (a test double on the host)
void ESS_FAR *VXD_CALL vxd_get_entry(u16 device_id);
int VXD_CALL vxd_raw_call(void ESS_FAR *entry, vxd_regs ESS_FAR *r);

// offsets in the device instance (ADI) that function 0001 copies
#define ADI_COPY_SIZE 0xE9 // the most 0001 copies
#define ADI_FLAGS 0x04
#define ADI_AUDIO_BASE 0x06
#define ADI_FM_BASE 0x08  // the FM port the driver uses: Audio_Base
#define ADI_FM_ALIAS 0x0A // the FM alias (388h), FFFFh if none
#define ADI_MPU_BASE 0x0C
#define ADI_MPU_IRQ 0x0E
#define ADI_IRQ 0x0F
#define ADI_DMA1 0x10
#define ADI_FLAGS_HI 0x13
#define ADI_VERSION 0x17
#define ADI_DSP_OWNER 0x35
#define ADI_DSP_LAST 0x39
#define ADI_FM_OWNER 0x3D
#define ADI_FM_LAST 0x41
#define ADI_MPU_OWNER 0x45
#define ADI_MPU_LAST 0x49
#define ADI_DEVNODE 0x55
#define ADI_DMA2 0x79

#define ADI_F_NODMA 0x0020      // no-DMA (PIO) emulation
#define ADI_F_MPU_SHARED 0x2000 // MPU-401 shares the audio IRQ

// feature bits of function 0400 (BX)
#define VXD_F_DOS_FM 0x0080    // the virtual FM chip (VirtualFM=1)
#define VXD_F_DOS_MIXER 0x0100 // Windows' mixer back (DosMixerRestore=1)
#define VXD_F_SETTINGS 0x0200  // CX holds the settings (version 1.11)
#define VXD_F_DOS_A1 0x0400    // Audio 1's filter bypassed (1.12)
#define VXD_F_REC_DSP 0x0800   // a recording takes the DSP (1.13)
#define VXD_F_FM_TIMED 0x1000  // DOS FM on its own clock (1.13)
#define VXD_F_DS_LOCK 0x2000   // DirectSound's Lock and Unlock (1.14)
#define VXD_F_DRQ_LATCH 0x4000 // the DRQ latch set (1.14)
#define VXD_F_SB16 0x8000      // a Sound Blaster 16 for DOS programs (1.15)

// the SYSTEM.INI settings the VxD runs with (0400, CX), 1 = on
#define VXD_S_API 0x0001        // [ES1869.VXD] RegisterAPI
#define VXD_S_VIRTUAL_FM 0x0002 // VirtualFM
#define VXD_S_TAKES_FM 0x0004   // DosTakesFM
#define VXD_S_KEEPS_FM 0x0008   // DosKeepsFM
#define VXD_S_FM_AUDIBLE 0x0010 // DosFMAudible
#define VXD_S_DOS_MIXER 0x0020  // DosMixerRestore
#define VXD_S_RESET_FM 0x0040   // ResetDosFM
#define VXD_S_REC_TAKES 0x0080  // RecordTakesDSP (version 1.13)
#define VXD_S_A2_4X 0x0100      // [ES1869.DRV] Audio2Oversampling
#define VXD_S_A2_FILTER 0x0200  // Audio2Filter
#define VXD_S_A1_FILTER 0x0400  // Audio1Filter (version 1.12)
#define VXD_S_FM_TIMED 0x0800   // [ES1869.VXD] DosFMDelay isn't 0 (1.13)
#define VXD_S_DS_LOCK 0x1000    // DirectSoundLock (version 1.14)
#define VXD_S_DRQ_LATCH 0x2000  // DrqLatch (1.14), default 0
#define VXD_S_SB16 0x4000       // SoundBlaster16 (1.15)
#define VXD_S_READ 0x8000       // read from SYSTEM.INI, else the defaults

// owner classes reported by function 040C
#define VXD_OWNER_NONE 0
#define VXD_OWNER_SELF 1    // the caller's VM, Windows itself
#define VXD_OWNER_OTHER 2   // another VM, a DOS box
#define VXD_OWNER_UNKNOWN 3 // stock driver, Windows' VM handle isn't known yet

struct vxd_owners {
  u8 dsp, fm, mpu; // VXD_OWNER_*
  u8 status;       // Audio_Base+Ch
  u16 adi_flags;
};

struct vxd_state {
  void ESS_FAR *entry; // 0 when AUDDRV isn't loaded
  u32 devnode;
  u16 version;     // function 0000
  u16 ext_version; // function 0400, 0 on the stock driver
  u16 ext_features;
  u16 ext_count;    // number of group 4 functions
  u16 ext_settings; // VXD_S_*, when ext_features has VXD_F_SETTINGS
  u8 adi[ADI_COPY_SIZE];
  u8 adi_valid;
  u8 dsp_taken; // vxd_dsp_begin acquired the DSP and has to release it
  u32 sys_vm;   // Windows' VM handle, learned from the first acquire
};

extern struct vxd_state vxd;

// find AUDDRV and read the version, device info and extension info
// returns 0, or ESSHW_ENODEV
int vxd_open(void);

// raw call: DX = fn, the rest comes from r (ECX is normally the devnode)
// returns 0, or the error code in AX when the carry flag is set
// (ESSHW_EFAIL when AX doesn't hold one)
int vxd_call(u16 fn, vxd_regs *r);

// 0001: copy the ADI into vxd.adi
int vxd_read_adi(void);
u16 vxd_adi_word(unsigned offset);
u32 vxd_adi_dword(unsigned offset);

// VXD_OWNER_* of an owner field of the ADI (stock driver)
int vxd_owner_class(u32 owner);

int vxd_dma_count(int channel, u16 *count); // 0004 (0 = audio 1)
int vxd_gpo_read(u8 *bits);                 // 0005 with EAX != 0
int vxd_config_port(u16 *port);             // 0008
int vxd_global_flag(u8 *flag);              // 000A
int vxd_fm_info(u16 *port);                 // 0101
int vxd_mpu_info(u16 *port, u8 *irq);       // 0301

// bracket direct port access with these (group 4 functions don't need it)
// the stock and the extended driver both trap the ports, so every port
// access from Windows gives the DSP to the Windows VM, and an access while
// a DOS box owns it pops up "device in use" and reads FFh
// vxd_dsp_begin acquires the DSP first (0002) and fails with ESSHW_EINUSE
// instead
// vxd_dsp_end releases it (0003) only if it was free before, which resets
// the DSP the same way closing a wave device does
// don't yield to other programs between the two
int vxd_dsp_begin(void);
void vxd_dsp_end(void);

// esshw hook for the group 4 functions
int vxd_ext_call(u16 fn, u8 bl, u8 bh, u8 al, u8 *result);
int vxd_ext_mixer_block(u8 ESS_FAR *buf); // 040B, 128 bytes
int vxd_ext_owners(struct vxd_owners *o); // 040C
// 040D, before a recording: a DOS box that has the DSP gives it up and
// goes on with a virtual Sound Blaster; ESSHW_EINUSE if it keeps it
int vxd_ext_take_dsp(void);
// 040E (1.27): *drivers bit 0 set when the VxD told Windows at the card's
// start that its ESFMOPL3.DRV is there (VXD_MIDI_OPL3)
#define VXD_MIDI_OPL3 0x0001
int vxd_ext_midi(u16 *drivers);
// 0410 (1.32): n samples (1 to VXD_STREAM_MAX) of the 3-D processor's
// output into buf, 4 bytes each as mixer 5Eh gives them (L's low and high
// byte, then R's), each read right after a rising edge of the processor's
// clock with pace, else as quickly as the port allows; *late = the samples
// read without their edge, when the clock didn't come
#define VXD_STREAM_MAX 256
int vxd_ext_stream(u8 ESS_FAR *buf, unsigned n, int pace, unsigned *late);

#endif /* VXDAPI_H */
