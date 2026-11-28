#ifndef HS_QUICKSAVE_H
#define HS_QUICKSAVE_H

#include <stdbool.h>

/*
 * In-RAM Quicksave / Quickload (SDRAM working memory, no USB stick required!)
 *
 * - Captures full active player/ship/loadout/level state in SDRAM.
 * - Quickloading inside the same level restores exact player position, armor,
 *   shields, weapon mode, score/cash, enemies, scroll offset, and event progress.
 * - Quickloading from another level or after returning to shop/title cleanly
 *   restores the saved mission/loadout snapshot.
 */

bool hs_quicksave_has_data(void);
void hs_quicksave_save(bool mid_level);
bool hs_quicksave_load(bool in_gameplay);

#endif /* HS_QUICKSAVE_H */
