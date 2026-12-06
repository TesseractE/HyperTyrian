#ifndef HS_CPU_P2_H
#define HS_CPU_P2_H

#include <stdbool.h>
#include "player.h"

/* Returns true if CPU Player 2 should control player[1] (active in-mission
 * twoPlayerMode, not demo/network/endLevel, and no physical Pad 2 detected). */
bool hs_cpu_p2_active(void);

/* Reset CPU P2 state at level start (default: Loose formation, unmerged). */
void hs_cpu_p2_reset(void);

/* Detect mid-mission Pad 2 unplug/replug transitions and notify player via toast. */
void hs_cpu_p2_poll_hotplug(void);

/* P1 wingman commands (triggered by P1 LT, RT, LT+RT, or RED without SELECT). */
void hs_cpu_p2_set_loose(void);
void hs_cpu_p2_set_tight(void);
void hs_cpu_p2_toggle_merge(void);
void hs_cpu_p2_toggle_weapon_mode(void);

/* Per-frame AI update for player[1] inside JE_playerMovement(). */
void hs_cpu_p2_update(Player *p2,
                      JE_integer *mouseXC,
                      JE_integer *mouseYC,
                      JE_boolean button[4],
                      bool *link_gun_analog,
                      float *link_gun_angle);

#endif /* HS_CPU_P2_H */
