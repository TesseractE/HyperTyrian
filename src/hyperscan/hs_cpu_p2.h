#ifndef HS_CPU_P2_H
#define HS_CPU_P2_H

#include <stdbool.h>
#include "player.h"

/* Returns true if CPU Player 2 should control player[1] (twoPlayerMode active
 * and no physical controller detected in Port 2). */
bool hs_cpu_p2_active(void);

/* Reset CPU P2 state at level start (default: Loose formation, unmerged). */
void hs_cpu_p2_reset(void);

/* P1 wingman commands (triggered by P1 LT, RT, or LT+RT without SELECT). */
void hs_cpu_p2_set_loose(void);
void hs_cpu_p2_set_tight(void);
void hs_cpu_p2_toggle_merge(void);

/* Per-frame AI update for player[1] inside JE_playerMovement(). */
void hs_cpu_p2_update(Player *p2,
                      JE_integer *mouseXC,
                      JE_integer *mouseYC,
                      JE_boolean button[4],
                      bool *link_gun_analog,
                      float *link_gun_angle);

#endif /* HS_CPU_P2_H */
