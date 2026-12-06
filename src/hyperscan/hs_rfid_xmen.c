#include "hs_rfid_xmen.h"
#include "hs_card.h"
#include "hs_video.h"
#include "hs_usb.h"

#include "config.h"
#include "episodes.h"
#include "font.h"
#include "fonthand.h"
#include "joystick.h"
#include "keyboard.h"
#include "mouse.h"
#include "nortsong.h"
#include "palette.h"
#include "player.h"
#include "sndmast.h"
#include "tyrian2.h"
#include "vga256d.h"
#include "video.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
	uint8_t cat;
	uint8_t id;
} hs_unlock_ref_t;

typedef struct
{
	uint16_t        card_num;
	const char     *printed;
	const char     *rarity;
	const char     *name;
	hs_unlock_ref_t unlocks[3];
	uint16_t        cash_bonus;
	uint8_t         armor_restore;
} hs_xmen_card_t;

#include "hs_rfid_table.inc"

/* Per-slot RFID unlock record (stored in HYPRRFID.DAT indexed by TYRIAN.SAV slot 0..21) */
typedef struct
{
	uint32_t valid;
	uint32_t ships;          /* bits 0..31 */
	uint64_t weapons;        /* bits 0..63 */
	uint32_t shields;        /* bits 0..31 */
	uint32_t gens;           /* bits 0..31 */
	uint64_t sidekicks;      /* bits 0..63 */
	uint8_t  cards_seen[16]; /* 128-bit mask of scanned X-Men cards */
} hs_rfid_slot_t;

typedef struct
{
	uint32_t       magic;
	uint32_t       slot_count;
	hs_rfid_slot_t slots[SAVE_FILES_NUM];
} hs_rfid_file_t;

#define HS_RFID_FILE_MAGIC 0x584D5432u /* "XMT2" per-slot RFID save table */

static hs_rfid_slot_t s_state;
static hs_rfid_file_t s_slot_table;
static hs_rfid_uid_use_t s_uid_uses[HS_RFID_UID_TRACK_MAX]; /* resets each new game / load / power-on */

static hs_rfid_uid_use_t *find_or_alloc_uid_use(uint16_t card_num, const uint8_t uid[4])
{
	uint8_t cn = (uint8_t)card_num;
	hs_rfid_uid_use_t *free_slot = NULL;
	for (uint32_t i = 0; i < HS_RFID_UID_TRACK_MAX; i++)
	{
		if (s_uid_uses[i].card_num == cn && memcmp(s_uid_uses[i].uid, uid, 4) == 0)
			return &s_uid_uses[i];
		if (!free_slot && s_uid_uses[i].card_num == 0u)
			free_slot = &s_uid_uses[i];
	}
	if (free_slot)
	{
		memcpy(free_slot->uid, uid, 4);
		free_slot->card_num = cn;
		free_slot->uses = 0u;
		return free_slot;
	}
	return NULL;
}
static bool s_shop_dirty = false;
static bool s_hud_dirty = false;

/* Canonical Front vs Rear weapon classification across all 5 Tyrian 2000 episodes
 * (including Super Arcade & secret weapons). Items 15 & 18 appear in both like LEVELS*.DAT. */
static const uint64_t k_front_weapon_mask =
	(1ull << 1)  | (1ull << 2)  | (1ull << 3)  | (1ull << 4)  | (1ull << 5)  |
	(1ull << 6)  | (1ull << 7)  | (1ull << 8)  | (1ull << 13) | (1ull << 15) |
	(1ull << 17) | (1ull << 18) | (1ull << 19) | (1ull << 20) | (1ull << 23) |
	(1ull << 25) | (1ull << 27) | (1ull << 35) | (1ull << 36) | (1ull << 37) |
	(1ull << 39) | (1ull << 40) | (1ull << 41) | (1ull << 42) | (1ull << 43) |
	(1ull << 44) | (1ull << 45) | (1ull << 46) | (1ull << 47);

static const uint64_t k_rear_weapon_mask =
	(1ull << 9)  | (1ull << 10) | (1ull << 11) | (1ull << 12) | (1ull << 14) |
	(1ull << 15) | (1ull << 18) | (1ull << 21) | (1ull << 22) | (1ull << 24) |
	(1ull << 26) | (1ull << 28) | (1ull << 29) | (1ull << 30) | (1ull << 31) |
	(1ull << 32) | (1ull << 33) | (1ull << 34) | (1ull << 38);

static void set_starter_unlocks(void)
{
	/* Basic starter items available immediately without tapping any RFID card:
	 *   Ship      : 1 (USP Talon)
	 *   Weapons   : 1 (Pulse-Cannon), 7 (Vulcan Cannon), 10 (Multi-Cannon Rear)
	 *   Shields   : 1 (Structural Integrity Field), 2 (Advanced Integrity Field)
	 *   Generator : 1 (Standard MR-9)
	 *   Sidekick  : 10 (Mini-Missile)
	 */
	s_state.ships     |= (1u << 0) | (1u << 1);
	s_state.weapons   |= (1ull << 0) | (1ull << 1) | (1ull << 7) | (1ull << 10);
	s_state.shields   |= (1u << 0) | (1u << 1) | (1u << 2);
	s_state.gens      |= (1u << 0) | (1u << 1);
	s_state.sidekicks |= (1ull << 0) | (1ull << 10);
}

static void ensure_item_names_loaded(void)
{
	if (ships[1].name[0] == '\0')
	{
		JE_byte prev_ep = episodeNum;
		if (episodeNum == 0 || episodeNum > 3)
			episodeNum = 1;
		JE_loadItemDat();
		episodeNum = prev_ep;
	}
}

static bool unlock_item(uint8_t cat, uint8_t id)
{
	if (cat == HS_CAT_NONE || id == 0)
		return false;

	bool is_new = false;
	switch (cat)
	{
	case HS_CAT_SHIP:
		if (id < 32) { is_new = !(s_state.ships & (1u << id)); s_state.ships |= (1u << id); }
		break;
	case HS_CAT_WEAPON:
		if (id < 64) { is_new = !(s_state.weapons & (1ull << id)); s_state.weapons |= (1ull << id); }
		break;
	case HS_CAT_SHIELD:
		if (id < 32) { is_new = !(s_state.shields & (1u << id)); s_state.shields |= (1u << id); }
		break;
	case HS_CAT_GEN:
		if (id < 32) { is_new = !(s_state.gens & (1u << id)); s_state.gens |= (1u << id); }
		break;
	case HS_CAT_SIDEKICK:
		if (id < 64) { is_new = !(s_state.sidekicks & (1ull << id)); s_state.sidekicks |= (1ull << id); }
		break;
	default:
		break;
	}
	return is_new;
}

static uint8_t upgrade_sel_to_cat(uint8_t sel)
{
	switch (sel)
	{
	case 2: return HS_CAT_SHIP;
	case 3:
	case 4: return HS_CAT_WEAPON;
	case 5: return HS_CAT_SHIELD;
	case 6: return HS_CAT_GEN;
	case 7:
	case 8: return HS_CAT_SIDEKICK;
	default: return HS_CAT_NONE;
	}
}

bool hs_rfid_is_unlocked(uint8_t upgrade_sel, uint8_t item_id)
{
	if (item_id == 0)
		return true;

	uint8_t cat = upgrade_sel_to_cat(upgrade_sel);
	switch (cat)
	{
	case HS_CAT_SHIP:     return (item_id < 32) && ((s_state.ships     & (1u << item_id)) != 0);
	case HS_CAT_WEAPON:   return (item_id < 64) && ((s_state.weapons   & (1ull << item_id)) != 0);
	case HS_CAT_SHIELD:   return (item_id < 32) && ((s_state.shields   & (1u << item_id)) != 0);
	case HS_CAT_GEN:      return (item_id < 32) && ((s_state.gens      & (1u << item_id)) != 0);
	case HS_CAT_SIDEKICK: return (item_id < 64) && ((s_state.sidekicks & (1ull << item_id)) != 0);
	default:              return true;
	}
}

static void rfid_load_slot_table(void)
{
	memset(&s_slot_table, 0, sizeof(s_slot_table));
	s_slot_table.magic = HS_RFID_FILE_MAGIC;
	s_slot_table.slot_count = SAVE_FILES_NUM;

	FILE *f = fopen("/save/HYPRRFID.DAT", "rb");
	if (!f)
		return;

	hs_rfid_file_t tmp;
	if (fread(&tmp, 1, sizeof(tmp), f) == sizeof(tmp) &&
	    tmp.magic == HS_RFID_FILE_MAGIC &&
	    tmp.slot_count == SAVE_FILES_NUM)
	{
		s_slot_table = tmp;
		printf("[RFID] Loaded per-slot unlock table from HYPRRFID.DAT\n");
	}
	fclose(f);
}

static void rfid_save_slot_table(void)
{
	s_slot_table.magic = HS_RFID_FILE_MAGIC;
	s_slot_table.slot_count = SAVE_FILES_NUM;

	FILE *f = fopen("/save/HYPRRFID.DAT", "wb");
	if (!f)
		return;
	fwrite(&s_slot_table, 1, sizeof(s_slot_table), f);
	fclose(f);
}

void hs_rfid_reset_run(void)
{
	memset(&s_state, 0, sizeof(s_state));
	s_state.valid = 1u;
	set_starter_unlocks();
	memset(s_uid_uses, 0, sizeof(s_uid_uses));
	s_shop_dirty = true;
}

void hs_rfid_save_slot(uint8_t slot)
{
	if (slot < 1 || slot > SAVE_FILES_NUM)
		return;
	s_state.valid = 1u;
	s_slot_table.slots[slot - 1] = s_state;
	rfid_save_slot_table();
	printf("[RFID] Saved unlocks to save slot %u (%u items)\n",
	       (unsigned)slot, (unsigned)hs_rfid_unlocked_count());
}

void hs_rfid_load_slot(uint8_t slot)
{
	hs_rfid_reset_run();
	if (slot < 1 || slot > SAVE_FILES_NUM)
		return;
	if (s_slot_table.slots[slot - 1].valid)
	{
		s_state = s_slot_table.slots[slot - 1];
		set_starter_unlocks();
		printf("[RFID] Restored unlocks from save slot %u (%u items)\n",
		       (unsigned)slot, (unsigned)hs_rfid_unlocked_count());
	}
	s_shop_dirty = true;
}

void hs_rfid_export_state(hs_rfid_state_t *out)
{
	if (!out)
		return;
	out->ships     = s_state.ships;
	out->weapons   = s_state.weapons;
	out->shields   = s_state.shields;
	out->gens      = s_state.gens;
	out->sidekicks = s_state.sidekicks;
	memcpy(out->cards_seen, s_state.cards_seen, sizeof(out->cards_seen));
	memcpy(out->uid_uses, s_uid_uses, sizeof(out->uid_uses));
}

void hs_rfid_import_state(const hs_rfid_state_t *in)
{
	if (!in)
		return;
	memset(&s_state, 0, sizeof(s_state));
	s_state.valid     = 1u;
	s_state.ships     = in->ships;
	s_state.weapons   = in->weapons;
	s_state.shields   = in->shields;
	s_state.gens      = in->gens;
	s_state.sidekicks = in->sidekicks;
	memcpy(s_state.cards_seen, in->cards_seen, sizeof(s_state.cards_seen));
	memcpy(s_uid_uses, in->uid_uses, sizeof(s_uid_uses));
	set_starter_unlocks();
	s_shop_dirty = true;
}

void hs_rfid_init(void)
{
	rfid_load_slot_table();
	hs_rfid_reset_run();
	s_shop_dirty = false;
}

static const char *lookup_item_label(uint8_t cat, uint8_t id)
{
	ensure_item_names_loaded();
	switch (cat)
	{
	case HS_CAT_SHIP:     return (id <= SHIP_NUM)   ? ships[id].name      : "Ship";
	case HS_CAT_WEAPON:   return (id <= PORT_NUM)   ? weaponPort[id].name : "Weapon";
	case HS_CAT_SHIELD:   return (id <= SHIELD_NUM) ? shields[id].name    : "Shield";
	case HS_CAT_GEN:      return (id <= POWER_NUM)  ? powerSys[id].name   : "Generator";
	case HS_CAT_SIDEKICK: return (id <= OPTION_NUM) ? options[id].name    : "Sidekick";
	default:              return "";
	}
}

static void apply_xmen_card(uint16_t card_num, const uint8_t uid[4])
{
	if (card_num < 1 || card_num > 119)
	{
		hs_video_toast("UNKNOWN X-MEN CARD", hs_rgb565(255, 120, 120), 2500);
		return;
	}

	const hs_xmen_card_t *c = &k_xmen_cards[card_num - 1];
	uint8_t seen_mask = (uint8_t)(1u << (card_num & 7u));
	if (!(s_state.cards_seen[card_num >> 3] & seen_mask))
	{
		s_state.cards_seen[card_num >> 3] |= seen_mask;
		s_shop_dirty = true;
	}

	int newly_unlocked = 0;
	const char *first_item = NULL;

	for (int i = 0; i < 3; i++)
	{
		if (c->unlocks[i].cat != HS_CAT_NONE && c->unlocks[i].id != 0)
		{
			if (unlock_item(c->unlocks[i].cat, c->unlocks[i].id))
			{
				newly_unlocked++;
				if (!first_item)
					first_item = lookup_item_label(c->unlocks[i].cat, c->unlocks[i].id);
			}
		}
	}

	if (newly_unlocked > 0)
		s_shop_dirty = true;

	/* Handle Cash & Armor Restore consumables (up to 3 uses per session per unique physical card UID) */
	bool has_consumable = (c->cash_bonus > 0 || c->armor_restore != 0);
	bool consumed = false;
	uint8_t uses_left = 0;
	hs_rfid_uid_use_t *uentry = has_consumable ? find_or_alloc_uid_use(card_num, uid) : NULL;

	if (has_consumable && uentry)
	{
		if (uentry->uses < HS_RFID_MAX_SESSION_USES)
		{
			uentry->uses++;
			uses_left = (uint8_t)(HS_RFID_MAX_SESSION_USES - uentry->uses);
			consumed = true;

			if (c->cash_bonus > 0)
			{
				player[0].cash += c->cash_bonus;
				if (twoPlayerMode)
					player[1].cash += c->cash_bonus;
				s_shop_dirty = true;
			}
			if (c->armor_restore)
			{
				for (int p = 0; p < (twoPlayerMode ? 2 : 1); p++)
				{
					if (player[p].initial_armor > 0 && player[p].armor < player[p].initial_armor)
						player[p].armor = player[p].initial_armor;
					if (player[p].shield_max > 0 && player[p].shield < player[p].shield_max)
						player[p].shield = player[p].shield_max;
				}
				s_shop_dirty = true;
				s_hud_dirty = true;
			}
		}
	}

	char msg[54];
	if (newly_unlocked > 0)
	{
		if (consumed && c->armor_restore && c->cash_bonus > 0)
			snprintf(msg, sizeof(msg), "%s: UNLOCK+%s+%uCR", c->name, twoPlayerMode ? "P1&P2 HEAL" : "HEAL", (unsigned)c->cash_bonus);
		else if (consumed && c->armor_restore)
			snprintf(msg, sizeof(msg), "%s: UNLOCK+%s", c->name, twoPlayerMode ? "P1&P2 FULL HEAL" : "FULL ARMOR");
		else if (consumed && c->cash_bonus > 0)
			snprintf(msg, sizeof(msg), "X-MEN %s: UNLOCK +%u CR!", c->name, (unsigned)c->cash_bonus);
		else if (first_item && first_item[0])
			snprintf(msg, sizeof(msg), "UNLOCKED: %s%s", first_item, (newly_unlocked > 1) ? " +MORE!" : "!");
		else
			snprintf(msg, sizeof(msg), "X-MEN %s: %d ITEMS UNLOCKED!", c->name, newly_unlocked);

		hs_video_toast(msg, hs_rgb565(100, 255, 140), 3500);
		JE_playSampleNum(S_POWERUP);
	}
	else if (consumed)
	{
		if (c->armor_restore && c->cash_bonus > 0)
			snprintf(msg, sizeof(msg), "%s: %s +%uCR (%u LEFT)", c->name, twoPlayerMode ? "P1+P2 HEAL" : "FULL HEAL", (unsigned)c->cash_bonus, (unsigned)uses_left);
		else if (c->armor_restore)
			snprintf(msg, sizeof(msg), "%s: %s (%u LEFT)", c->name, twoPlayerMode ? "P1+P2 FULL HEAL!" : "ARMOR+SHIELD FULL!", (unsigned)uses_left);
		else
			snprintf(msg, sizeof(msg), "%s: +%u CASH! (%u LEFT)", c->name, (unsigned)c->cash_bonus, (unsigned)uses_left);

		hs_video_toast(msg, hs_rgb565(255, 230, 80), 3500);
		JE_playSampleNum(S_ITEM);
	}
	else if (has_consumable)
	{
		snprintf(msg, sizeof(msg), "%s: NO CHARGES LEFT (0/3)", c->name);
		hs_video_toast(msg, hs_rgb565(255, 150, 80), 3000);
		JE_playSampleNum(S_CLINK);
	}
	else
	{
		snprintf(msg, sizeof(msg), "X-MEN %s: ALREADY UNLOCKED", c->name);
		hs_video_toast(msg, hs_rgb565(160, 220, 255), 2500);
		JE_playSampleNum(S_CLICK);
	}

	printf("[RFID] X-Men #%u (%s) uid=%02X%02X%02X%02X: new=%d cash=%u armor=%u uses=%u/%u p1=(%u/%u) p2=(%u/%u)\n",
	       (unsigned)card_num, c->name,
	       (unsigned)uid[0], (unsigned)uid[1], (unsigned)uid[2], (unsigned)uid[3],
	       newly_unlocked,
	       consumed ? (unsigned)c->cash_bonus : 0u,
	       consumed ? (unsigned)c->armor_restore : 0u,
	       uentry ? (unsigned)uentry->uses : 0u, (unsigned)HS_RFID_MAX_SESSION_USES,
	       (unsigned)player[0].armor, (unsigned)player[0].shield,
	       (unsigned)player[1].armor, (unsigned)player[1].shield);
}

void hs_rfid_poll(void)
{
	hs_card_id_t card;
	if (!hs_card_poll_tap(&card))
		return;

	if (card.game_id != HS_CARD_GAME_XMEN)
	{
		hs_video_toast("TAP AN X-MEN CARD TO UNLOCK!", hs_rgb565(255, 140, 140), 2500);
		JE_playSampleNum(S_CLINK);
		return;
	}

	apply_xmen_card(card.card_num, card.uid);
}

bool hs_rfid_is_shop_dirty(void)
{
	return s_shop_dirty;
}

bool hs_rfid_consume_shop_dirty(void)
{
	bool d = s_shop_dirty;
	s_shop_dirty = false;
	return d;
}

bool hs_rfid_is_hud_dirty(void)
{
	return s_hud_dirty;
}

bool hs_rfid_consume_hud_dirty(void)
{
	bool d = s_hud_dirty;
	s_hud_dirty = false;
	return d;
}

static void add_unique_item(int avail_row, uint8_t item_id)
{
	if (itemAvailMax[avail_row] >= ITEM_AVAIL_MAX_COLS)
		return;
	for (int i = 0; i < itemAvailMax[avail_row]; i++)
	{
		if (itemAvail[avail_row][i] == item_id)
			return;
	}
	itemAvail[avail_row][itemAvailMax[avail_row]++] = item_id;
}

static uint32_t item_sort_cost(int avail_row, uint8_t id)
{
	if (id == 0)
		return 0xFFFFFFFFu; /* "None" always sorts last, right before DONE */
	switch (avail_row)
	{
	case 0: return (id <= SHIP_NUM)   ? ships[id].cost      : 0;
	case 1:
	case 2: return (id <= PORT_NUM)   ? weaponPort[id].cost : 0;
	case 3: return (id <= POWER_NUM)  ? powerSys[id].cost   : 0;
	case 5:
	case 6: return (id <= OPTION_NUM) ? options[id].cost    : 0;
	case 8: return (id <= SHIELD_NUM) ? shields[id].cost    : 0;
	default: return id;
	}
}

static void sort_avail_row(int avail_row)
{
	int n = itemAvailMax[avail_row];
	for (int i = 0; i < n - 1; i++)
	{
		for (int j = i + 1; j < n; j++)
		{
			uint8_t a = itemAvail[avail_row][i];
			uint8_t b = itemAvail[avail_row][j];
			uint32_t ca = item_sort_cost(avail_row, a);
			uint32_t cb = item_sort_cost(avail_row, b);
			if (cb < ca || (cb == ca && b < a))
			{
				itemAvail[avail_row][i] = b;
				itemAvail[avail_row][j] = a;
			}
		}
	}
}

void hs_rfid_populate_shop_unlocks(void)
{
	/* Rebuild ALL 7 shop category rows purely from:
	 *   (a) the player's currently equipped item (if non-zero), PLUS
	 *   (b) all unlocked items (starters + tapped X-Men RFID cards) for that category.
	 * Locked items are NEVER added (100% invisible), and any RFID-unlocked item
	 * appears immediately regardless of what planet/episode the player is currently on.
	 *
	 * itemAvail row mapping in OpenTyrian:
	 *   row 0 = Ships, row 1 = Front Weapons, row 2 = Rear Weapons,
	 *   row 3 = Generator, row 5 = Left Sidekick, row 6 = Right Sidekick, row 8 = Shield
	 */
	static const int k_rows[7] = { 0, 1, 2, 3, 5, 6, 8 };
	for (int r = 0; r < 7; r++)
	{
		int row = k_rows[r];
		memset(itemAvail[row], 0, sizeof(itemAvail[row]));
		itemAvailMax[row] = 0;
	}

	/* Ships (row 0) */
	if (player[0].items.ship != 0)
		add_unique_item(0, player[0].items.ship);
	for (uint8_t id = 1; id <= SHIP_NUM; id++)
	{
		if (s_state.ships & (1u << id))
			add_unique_item(0, id);
	}

	/* Front Weapons (row 1) */
	if (player[0].items.weapon[FRONT_WEAPON].id != 0)
		add_unique_item(1, player[0].items.weapon[FRONT_WEAPON].id);
	for (uint8_t id = 1; id <= PORT_NUM && id < 64; id++)
	{
		if ((s_state.weapons & (1ull << id)) && (k_front_weapon_mask & (1ull << id)))
			add_unique_item(1, id);
	}

	/* Rear Weapons (row 2) — include 0 ("None") so player can sell/unequip */
	if (player[0].items.weapon[REAR_WEAPON].id != 0)
		add_unique_item(2, player[0].items.weapon[REAR_WEAPON].id);
	for (uint8_t id = 1; id <= PORT_NUM && id < 64; id++)
	{
		if ((s_state.weapons & (1ull << id)) && (k_rear_weapon_mask & (1ull << id)))
			add_unique_item(2, id);
	}
	add_unique_item(2, 0);

	/* Generators (row 3) */
	if (player[0].items.generator != 0)
		add_unique_item(3, player[0].items.generator);
	for (uint8_t id = 1; id <= POWER_NUM; id++)
	{
		if (s_state.gens & (1u << id))
			add_unique_item(3, id);
	}

	/* Left & Right Sidekicks (rows 5 & 6) — include 0 ("None") */
	if (player[0].items.sidekick[LEFT_SIDEKICK] != 0)
		add_unique_item(5, player[0].items.sidekick[LEFT_SIDEKICK]);
	if (player[0].items.sidekick[RIGHT_SIDEKICK] != 0)
		add_unique_item(6, player[0].items.sidekick[RIGHT_SIDEKICK]);
	for (uint8_t id = 1; id <= OPTION_NUM && id < 64; id++)
	{
		if (s_state.sidekicks & (1ull << id))
		{
			add_unique_item(5, id);
			add_unique_item(6, id);
		}
	}
	add_unique_item(5, 0);
	add_unique_item(6, 0);

	/* Shields (row 8) */
	if (player[0].items.shield != 0)
		add_unique_item(8, player[0].items.shield);
	for (uint8_t id = 1; id <= SHIELD_NUM; id++)
	{
		if (s_state.shields & (1u << id))
			add_unique_item(8, id);
	}

	for (int r = 0; r < 7; r++)
		sort_avail_row(k_rows[r]);
}

uint32_t hs_rfid_unlocked_count(void)
{
	uint32_t n = 0;
	for (int i = 1; i <= SHIP_NUM; i++)   if (s_state.ships     & (1u << i))   n++;
	for (int i = 1; i <= PORT_NUM && i < 64; i++) if (s_state.weapons   & (1ull << i)) n++;
	for (int i = 1; i <= SHIELD_NUM; i++) if (s_state.shields   & (1u << i))   n++;
	for (int i = 1; i <= POWER_NUM; i++)  if (s_state.gens      & (1u << i))   n++;
	for (int i = 1; i <= OPTION_NUM && i < 64; i++) if (s_state.sidekicks & (1ull << i)) n++;
	return n;
}

/* =========================================================================
 * In-Game Instructions Viewer: Saves (USB/RAM), Controls, Christmas,
 * and Complete X-Men RFID Card Unlock & Bonus Directory
 * ========================================================================= */
#define GUIDE_CARDS_PER_PAGE 6
#define GUIDE_INFO_PAGES     2
#define GUIDE_REL_PAGES      ((HS_XMEN_RELEASED_COUNT + GUIDE_CARDS_PER_PAGE - 1) / GUIDE_CARDS_PER_PAGE)
#define GUIDE_TOTAL_PAGES    (GUIDE_INFO_PAGES + GUIDE_REL_PAGES)

static void draw_guide_line(int x, int y, const char *s, Uint8 hue, Sint8 val)
{
	drawFontHv(VGAScreen, x, y, s, FONT_SMALL, hue, val);
}

static void format_card_effects(const hs_xmen_card_t *c, char *out, size_t out_sz)
{
	out[0] = '\0';
	size_t pos = 0;
	for (int i = 0; i < 3; i++)
	{
		if (c->unlocks[i].cat == HS_CAT_NONE || c->unlocks[i].id == 0)
			continue;
		const char *lbl = lookup_item_label(c->unlocks[i].cat, c->unlocks[i].id);
		if (!lbl || !lbl[0])
			continue;
		size_t len = strlen(lbl);
		while (len > 0 && lbl[len - 1] == ' ')
			len--;
		if (len == 0)
			continue;
		int n = snprintf(out + pos, out_sz - pos, "%s%.*s",
		                 (pos > 0) ? ", " : "", (int)len, lbl);
		if (n > 0)
		{
			pos += (size_t)n;
			if (pos >= out_sz - 1)
				break;
		}
	}
	if (c->cash_bonus > 0 && pos < out_sz - 1)
	{
		int n = snprintf(out + pos, out_sz - pos, "%s+%uCR", (pos > 0) ? " " : "", (unsigned)c->cash_bonus);
		if (n > 0) pos += (size_t)n;
	}
	if (c->armor_restore && pos < out_sz - 1)
	{
		snprintf(out + pos, out_sz - pos, "%s+HEAL", (pos > 0) ? " " : "");
	}
}

void hs_rfid_show_instructions_guide(void)
{
	ensure_item_names_loaded();

	int page = 0; /* 0 .. GUIDE_TOTAL_PAGES - 1 */
	const int xCenter = 320 / 2;

	for (;;)
	{
		setFrameCount(1);
		hs_rfid_consume_shop_dirty();

		memcpy(VGAScreen->pixels, VGAScreen2->pixels, (size_t)VGAScreen->pitch * VGAScreen->h);
		fill_rectangle_wh(VGAScreen, 0, 190, 320, 10, 0);

		const char *header = "HyperScan Guide";
		if (page == 0)
			header = "Saves, Controls + Xmas";
		else if (page == 1)
			header = "X-Men RFID Card System";
		else
			header = "X-Men Black Series Cards";

		drawFontHvShadowAligned(VGAScreen, xCenter, 2, header, FONT_NORMAL, ALIGN_CENTER, 15, -2, false, 2);

		if (page == 0)
		{
			int y = 20;
			draw_guide_line(8, y, "DISC + USB FLASH DRIVE SAVES:", 15, 3); y += 10;
			draw_guide_line(12, y, "- Game + all data run strictly from CD/DVD.", 12, 2); y += 9;
			draw_guide_line(12, y, "- USB saves per-slot progress + RFID unlocks:", 12, 2); y += 9;
			draw_guide_line(16, y, "TYRIAN.SAV, OPENTYR.CFG, HYPRRFID.DAT", 13, 4); y += 9;
			draw_guide_line(12, y, "- No USB stick? Plays + quicksaves in RAM.", 12, 2); y += 12;

			draw_guide_line(8, y, "IN-RAM QUICKSAVES (INCLUDES RFID UNLOCKS):", 15, 3); y += 10;
			draw_guide_line(12, y, "- SELECT + LT : Quicksave to working RAM", 13, 4); y += 9;
			draw_guide_line(12, y, "- SELECT + RT : Quickload from working RAM", 13, 4); y += 9;
			draw_guide_line(12, y, "- Also in Pause Menu (press START in flight).", 12, 2); y += 12;

			draw_guide_line(8, y, "CHRISTMAS MODE (NO INTERNAL CLOCK):", 15, 3); y += 10;
			draw_guide_line(12, y, "- Hold RED + GREEN on Pad 1 as the HyperScan", 12, 2); y += 9;
			draw_guide_line(12, y, "  boot logo finishes + HyperTyrian loads.", 12, 2); y += 12;

			draw_guide_line(8, y, "FLIGHT CONTROLS (PADS 1 + 2):", 15, 3); y += 10;
			draw_guide_line(12, y, "Stick:Move  GREEN:Fire  RED:Rear Mode", 13, 3); y += 9;
			draw_guide_line(12, y, "YEL/LT:Left SK  BLU/RT:Right SK  START:Menu", 13, 3); y += 9;
			draw_guide_line(12, y, "2P CPU: LS:Loose  RS:Tight  LS+RS:Merge", 13, 3);
		}
		else if (page == 1)
		{
			uint32_t scanned_rel = 0;
			for (size_t k = 0; k < HS_XMEN_RELEASED_COUNT; k++)
			{
				uint8_t cid = k_xmen_guide_order[k];
				if (s_state.cards_seen[cid >> 3] & (1u << (cid & 7u)))
					scanned_rel++;
			}

			int y = 20;
			char stat[64];
			snprintf(stat, sizeof(stat), "RUN STATUS: %u/113 UNLOCKED  USB: %s",
			         (unsigned)hs_rfid_unlocked_count(),
			         hs_usb_available() ? "READY" : "RAM ONLY");
			draw_guide_line(8, y, stat, 12, 5); y += 10;

			snprintf(stat, sizeof(stat), "CARDS TRIGGERED: %u/%u  (HIGHLIGHTED = SCANNED)",
			         (unsigned)scanned_rel, (unsigned)HS_XMEN_RELEASED_COUNT);
			draw_guide_line(8, y, stat, 14, 5); y += 12;

			draw_guide_line(8, y, "STRICTLY READ-ONLY X-MEN INTELLICARDS:", 15, 3); y += 10;
			draw_guide_line(12, y, "- HyperTyrian NEVER writes to your cards.", 12, 2); y += 9;
			draw_guide_line(12, y, "- Unlocks stay with your run, RAM Quicksave,", 12, 2); y += 9;
			draw_guide_line(12, y, "  and saved game slot (fresh on New Game).", 12, 2); y += 11;

			draw_guide_line(8, y, "SHOP UNLOCKS + RARITY:", 15, 3); y += 10;
			draw_guide_line(12, y, "- Locked gear stays hidden until unlocked.", 12, 2); y += 9;
			draw_guide_line(12, y, "- Tap an X-Men card to unlock immediately", 12, 2); y += 9;
			draw_guide_line(12, y, "  in the shop (regardless of planet/stage!).", 12, 2); y += 9;
			draw_guide_line(12, y, "- All 105 items unlock via Black Series #001-#057.", 12, 2); y += 11;

			draw_guide_line(8, y, "BONUS CASH + ARMOR RESTORE (3x/SESSION):", 15, 3); y += 10;
			draw_guide_line(12, y, "- +CR/+HEAL cards work 3x/sess (P01:+20K+HEAL)", 12, 2); y += 9;
			draw_guide_line(12, y, "- Rarity: ST=Start CM=Com RA=Rare UL=Ultra", 13, 3);
		}
		else
		{
			int sub_page = page - GUIDE_INFO_PAGES;
			int start = sub_page * GUIDE_CARDS_PER_PAGE;

			int y = 20;
			for (int i = 0; i < GUIDE_CARDS_PER_PAGE; i++)
			{
				int idx = start + i;
				if (idx >= (int)HS_XMEN_RELEASED_COUNT)
					break;

				uint8_t cid = k_xmen_guide_order[idx];
				const hs_xmen_card_t *c = &k_xmen_cards[cid - 1];
				bool seen = (s_state.cards_seen[cid >> 3] & (1u << (cid & 7u))) != 0;

				/* Check session consumable usage count for this card (if any) */
				uint8_t max_uses = 0;
				bool has_consumable = (c->cash_bonus > 0 || c->armor_restore != 0);
				if (has_consumable)
				{
					for (uint32_t u = 0; u < HS_RFID_UID_TRACK_MAX; u++)
					{
						if (s_uid_uses[u].card_num == cid && s_uid_uses[u].uses > max_uses)
							max_uses = s_uid_uses[u].uses;
					}
				}

				if (seen)
				{
					/* Highlight bar behind triggered cards using pic 2 (palettes[7]) colors:
					 * deep illuminated cyan-navy pill + vivid gold left accent + cyan top/bottom border */
					fill_rectangle_wh(VGAScreen, 4, y - 2, 312, 22, (Uint8)(13 * 16 + 2));
					fill_rectangle_wh(VGAScreen, 4, y - 2, 3, 22, (Uint8)(14 * 16 + 11));
					fill_rectangle_wh(VGAScreen, 7, y - 2, 309, 1, (Uint8)(13 * 16 + 7));
					fill_rectangle_wh(VGAScreen, 7, y + 19, 309, 1, (Uint8)(13 * 16 + 7));
				}

				char badge[12];
				if (seen && has_consumable && max_uses > 0)
					snprintf(badge, sizeof(badge), "[%u/3]", (unsigned)max_uses);
				else if (seen)
					snprintf(badge, sizeof(badge), "[ON]");
				else
					badge[0] = '\0';

				char line1[64];
				if (badge[0] != '\0')
					snprintf(line1, sizeof(line1), "#%s [%s] %s %s",
					         c->printed, c->rarity, c->name, badge);
				else
					snprintf(line1, sizeof(line1), "#%s [%s] %s (xmen%03u)",
					         c->printed, c->rarity, c->name, (unsigned)cid);
				if (strlen(line1) > 48)
					line1[48] = '\0';

				char eff[96];
				format_card_effects(c, eff, sizeof(eff));
				char line2[56];
				snprintf(line2, sizeof(line2), "  %.48s", eff);

				if (seen)
				{
					draw_guide_line(10, y,     line1, 14, 6);
					draw_guide_line(10, y + 9, line2, 8,  5);
				}
				else
				{
					draw_guide_line(10, y,     line1, 11, 0);
					draw_guide_line(10, y + 9, line2, 12, 0);
				}
				y += 27;
			}
		}

		char footer_l[40], footer_r[32];
		snprintf(footer_l, sizeof(footer_l), "L/R:Page  LS/RS:+/-5  BLUE:Back");
		snprintf(footer_r, sizeof(footer_r), "Page %d/%d", page + 1, (int)GUIDE_TOTAL_PAGES);
		drawFontHvAligned(VGAScreen, 6, 192, footer_l, FONT_SMALL, ALIGN_LEFT, 13, 4);
		drawFontHvAligned(VGAScreen, 314, 192, footer_r, FONT_SMALL, ALIGN_RIGHT, 15, 4);

		while (true)
		{
			JE_showVGA();
			waitUntilElapsed();
			push_joysticks_as_keyboard();
			handleSdlEvents();
			if (hasInput(INPUT_NO_MOTION) || hs_rfid_is_shop_dirty())
				break;
			setFrameCount(1);
		}

		if (hs_rfid_is_shop_dirty())
			continue;

		MouseInput mouseInput;
		KeyboardInput keyboardInput;
		bool exit_guide = false;

		if (mouseGetInput(INPUT_NO_MOTION, &mouseInput))
		{
			if (mouseInput.button == SDL_BUTTON_RIGHT)
				exit_guide = true;
			else if (mouseInput.button == SDL_BUTTON_LEFT)
			{
				JE_playSampleNum(S_CURSOR);
				page = (mouseInput.x < xCenter) ? page - 1 : page + 1;
			}
		}
		else if (keyboardGetInput(&keyboardInput))
		{
			switch (keyboardInput.scancode)
			{
			case SDL_SCANCODE_LEFT:
			case SDL_SCANCODE_UP:
				JE_playSampleNum(S_CURSOR);
				page -= 1;
				break;
			case SDL_SCANCODE_RIGHT:
			case SDL_SCANCODE_DOWN:
			case SDL_SCANCODE_SPACE:
			case SDL_SCANCODE_RETURN:
				JE_playSampleNum(S_CURSOR);
				page += 1;
				break;
			case SDL_SCANCODE_PAGEUP:
				JE_playSampleNum(S_CURSOR);
				page -= 5;
				break;
			case SDL_SCANCODE_PAGEDOWN:
				JE_playSampleNum(S_CURSOR);
				page += 5;
				break;
			case SDL_SCANCODE_ESCAPE:
				JE_playSampleNum(S_SPRING);
				exit_guide = true;
				break;
			default:
				break;
			}
		}

		if (exit_guide)
			return;

		if (page < 0)
			page = (int)GUIDE_TOTAL_PAGES - 1;
		else if (page >= (int)GUIDE_TOTAL_PAGES)
			page = 0;
	}
}
