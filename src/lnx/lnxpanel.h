/*
 * What ess3d on Linux shows of a simulated chip, which the host test's
 * reference drawing of the panel shows too.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef LNXPANEL_H
#define LNXPANEL_H

#define LNX_SIM_STATUS "simulated ES1869" // the status strip with --sim

// 5Eh of the simulated chip: the full gain, 4 times 52h, while it's on
#define LNX_SIM_LIVE(r50, r52) (((r50) & 0x0C) == 0x0C ? ((r52) & 0x3F) * 4 : 0)

// the bursts of the output a shot shows, simulated with --sim (panel_sim)
#define LNX_SHOT_BURSTS 12

#endif /* LNXPANEL_H */
