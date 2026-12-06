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
#define HS_RFID_UID_TRACK_MAX    64u

typedef struct
{
	uint8_t uid[4];
	uint8_t card_num;
	uint8_t uses;
} hs_rfid_uid_use_t;

typedef struct
{
	uint32_t ships;
	uint64_t weapons;
	uint32_t shields;
	uint32_t gens;
	uint64_t sidekicks;
	uint8_t  cards_seen[16];
	hs_rfid_uid_use_t uid_uses[HS_RFID_UID_TRACK_MAX];
} hs_rfid_state_t;

void hs_rfid_init(void);
void hs_rfid_poll(void);

/* Reset active run's RFID unlocks back to starter items only (called on New Game / Title). */
void hs_rfid_reset_run(void);

/* Per-save-slot persistence tied to TYRIAN.SAV slots (1..SAVE_FILES_NUM) via HYPRRFID.DAT. */
void hs_rfid_save_slot(uint8_t slot);
void hs_rfid_load_slot(uint8_t slot);

/* Snapshot/restore active run's RFID unlocks inside RAM Quicksaves. */
void hs_rfid_export_state(hs_rfid_state_t *out);
void hs_rfid_import_state(const hs_rfid_state_t *in);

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
bool hs_rfid_is_hud_dirty(void);
bool hs_rfid_consume_hud_dirty(void);
void hs_rfid_populate_shop_unlocks(void);

uint32_t hs_rfid_unlocked_count(void);

/* In-game Instructions guide (USB/RAM saves, Christmas trigger, controls, X-Men RFID card list). */
void hs_rfid_show_instructions_guide(void);

#endif /* HS_RFID_XMEN_H */
