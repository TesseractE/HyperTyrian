#ifndef HS_RFID_XMEN_H
#define HS_RFID_XMEN_H

#include <stdbool.h>
#include <stdint.h>

enum
{
	HS_CAT_NONE     = 0,
	HS_CAT_SHIP     = 1,
	HS_CAT_WEAPON   = 2,
	HS_CAT_SHIELD   = 3,
	HS_CAT_GEN      = 4,
	HS_CAT_SIDEKICK = 5,
};

#define HS_RFID_MAX_SESSION_USES 3u

void hs_rfid_init(void);
void hs_rfid_poll(void);

/* Check if a Tyrian 2000 shop item is unlocked.
 * upgrade_sel matches game_menu.c curSel[MENU_UPGRADES]:
 *   2 = Ship, 3 = Front Weapon, 4 = Rear Weapon,
 *   5 = Shield, 6 = Generator, 7 = Left Sidekick, 8 = Right Sidekick
 */
bool hs_rfid_is_unlocked(uint8_t upgrade_sel, uint8_t item_id);

/* Inject newly unlocked RFID items into the current shop's itemAvail lists
 * when a card is tapped inside JE_itemScreen, or return whether a new unlock happened. */
bool hs_rfid_is_shop_dirty(void);
bool hs_rfid_consume_shop_dirty(void);
void hs_rfid_populate_shop_unlocks(void);

/* Persistence (HYPRRFID.DAT on USB if available, otherwise RAM). */
void hs_rfid_load(void);
void hs_rfid_save(void);

uint32_t hs_rfid_unlocked_count(void);

/* In-game Instructions guide (USB/RAM saves, Christmas trigger, controls, X-Men RFID card list). */
void hs_rfid_show_instructions_guide(void);

#endif /* HS_RFID_XMEN_H */
