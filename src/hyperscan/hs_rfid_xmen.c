#include "hs_rfid_xmen.h"
#include "hs_card.h"
#include "hs_video.h"
#include "hs_usb.h"

#include "config.h"
#include "episodes.h"
#include "nortsong.h"
#include "player.h"
#include "sndmast.h"
#include "tyrian2.h"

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
	const char     *name;
	hs_unlock_ref_t unlocks[3];
	uint16_t        cash_bonus;
	uint8_t         armor_restore;
} hs_xmen_card_t;

#include "hs_rfid_table.inc"

/* Bitsets for unlocked items per category */
typedef struct
{
	uint32_t magic;
	uint32_t ships;        /* bits 0..31 */
	uint64_t weapons;      /* bits 0..63 */
	uint32_t shields;      /* bits 0..31 */
	uint32_t gens;         /* bits 0..31 */
	uint64_t sidekicks;    /* bits 0..63 */
	uint8_t  cards_seen[16]; /* 128-bit mask of scanned X-Men cards */
} hs_rfid_save_t;

#define HS_RFID_MAGIC 0x584D5431u /* "XMT1" */

static hs_rfid_save_t s_state;
static uint8_t s_session_uses[120]; /* resets each power-on / session */
static bool s_shop_dirty = false;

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

void hs_rfid_load(void)
{
	memset(&s_state, 0, sizeof(s_state));
	s_state.magic = HS_RFID_MAGIC;
	set_starter_unlocks();

	FILE *f = fopen("/save/HYPRRFID.DAT", "rb");
	if (!f)
		return;

	hs_rfid_save_t tmp;
	if (fread(&tmp, 1, sizeof(tmp), f) == sizeof(tmp) && tmp.magic == HS_RFID_MAGIC)
	{
		s_state = tmp;
		set_starter_unlocks();
		printf("[RFID] Loaded unlocks from HYPRRFID.DAT\n");
	}
	fclose(f);
}

void hs_rfid_save(void)
{
	FILE *f = fopen("/save/HYPRRFID.DAT", "wb");
	if (!f)
		return;
	fwrite(&s_state, 1, sizeof(s_state), f);
	fclose(f);
}

void hs_rfid_init(void)
{
	memset(s_session_uses, 0, sizeof(s_session_uses));
	s_shop_dirty = false;
	hs_rfid_load();
}

static const char *lookup_item_label(uint8_t cat, uint8_t id)
{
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

static void apply_xmen_card(uint16_t card_num)
{
	if (card_num < 1 || card_num > 119)
	{
		hs_video_toast("UNKNOWN X-MEN CARD", hs_rgb565(255, 120, 120), 2500);
		return;
	}

	const hs_xmen_card_t *c = &k_xmen_cards[card_num - 1];
	s_state.cards_seen[card_num >> 3] |= (uint8_t)(1u << (card_num & 7u));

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
	{
		s_shop_dirty = true;
		hs_rfid_save();
	}

	/* Handle Cash & Armor Restore consumables (up to 3 uses per session per card) */
	bool has_consumable = (c->cash_bonus > 0 || c->armor_restore != 0);
	bool consumed = false;
	uint8_t uses_left = 0;

	if (has_consumable)
	{
		if (s_session_uses[card_num] < HS_RFID_MAX_SESSION_USES)
		{
			s_session_uses[card_num]++;
			uses_left = (uint8_t)(HS_RFID_MAX_SESSION_USES - s_session_uses[card_num]);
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
					if (player[p].initial_armor > 0)
						player[p].armor = player[p].initial_armor;
					if (player[p].shield_max > 0)
						player[p].shield = player[p].shield_max;
				}
				s_shop_dirty = true;
			}
		}
	}

	char msg[54];
	if (newly_unlocked > 0)
	{
		if (consumed && c->armor_restore && c->cash_bonus > 0)
			snprintf(msg, sizeof(msg), "X-MEN %s: UNLOCK+HEAL+%uCR", c->name, (unsigned)c->cash_bonus);
		else if (consumed && c->armor_restore)
			snprintf(msg, sizeof(msg), "X-MEN %s: UNLOCK+FULL ARMOR", c->name);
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
			snprintf(msg, sizeof(msg), "%s: ARMOR FULL +%uCR (%u LEFT)", c->name, (unsigned)c->cash_bonus, (unsigned)uses_left);
		else if (c->armor_restore)
			snprintf(msg, sizeof(msg), "%s: ARMOR RESTORED! (%u LEFT)", c->name, (unsigned)uses_left);
		else
			snprintf(msg, sizeof(msg), "%s: +%u CASH! (%u LEFT)", c->name, (unsigned)c->cash_bonus, (unsigned)uses_left);

		hs_video_toast(msg, hs_rgb565(255, 230, 80), 3500);
		JE_playSampleNum(S_ITEM);
	}
	else if (has_consumable)
	{
		snprintf(msg, sizeof(msg), "%s: NO CHARGES LEFT THIS SESSION", c->name);
		hs_video_toast(msg, hs_rgb565(255, 160, 100), 2500);
		JE_playSampleNum(S_CLINK);
	}
	else
	{
		snprintf(msg, sizeof(msg), "X-MEN %s: ALREADY UNLOCKED", c->name);
		hs_video_toast(msg, hs_rgb565(160, 220, 255), 2500);
		JE_playSampleNum(S_CLICK);
	}

	printf("[RFID] X-Men #%u (%s): new=%d cash=%u armor=%u uses=%u/%u\n",
	       (unsigned)card_num, c->name, newly_unlocked,
	       consumed ? (unsigned)c->cash_bonus : 0u,
	       consumed ? (unsigned)c->armor_restore : 0u,
	       (unsigned)s_session_uses[card_num], (unsigned)HS_RFID_MAX_SESSION_USES);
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

	apply_xmen_card(card.card_num);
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

static void add_item_if_room(int avail_row, uint8_t item_id)
{
	for (int i = 0; i < itemAvailMax[avail_row]; i++)
	{
		if (itemAvail[avail_row][i] == item_id)
			return;
	}
	/* Standard Tyrian shop screen shows up to 6 entries comfortably (indices 0..5).
	 * Prefer replacing a still-locked planet item if the list is already at 6. */
	if (itemAvailMax[avail_row] < 6)
	{
		itemAvail[avail_row][itemAvailMax[avail_row]++] = item_id;
		return;
	}
}

void hs_rfid_populate_shop_unlocks(void)
{
	/* itemAvail row mapping in OpenTyrian:
	 *   row 0 = Ships, row 1 = Front Weapons, row 2 = Rear Weapons,
	 *   row 3 = Generator, row 5 = Left Sidekick, row 6 = Right Sidekick, row 8 = Shield
	 * Ensure unlocked starter/RFID items appear when there is room. */
	for (uint8_t id = 1; id <= SHIP_NUM; id++)
	{
		if (s_state.ships & (1u << id))
			add_item_if_room(0, id);
	}
	for (uint8_t id = 1; id <= POWER_NUM; id++)
	{
		if (s_state.gens & (1u << id))
			add_item_if_room(3, id);
	}
	for (uint8_t id = 1; id <= SHIELD_NUM; id++)
	{
		if (s_state.shields & (1u << id))
			add_item_if_room(8, id);
	}
}

uint32_t hs_rfid_unlocked_count(void)
{
	uint32_t c = 0;
	for (int i = 1; i <= SHIP_NUM; i++)   if (s_state.ships & (1u << i)) c++;
	for (int i = 1; i <= 47; i++)         if (i != 16 && (s_state.weapons & (1ull << i))) c++;
	for (int i = 1; i <= SHIELD_NUM; i++) if (s_state.shields & (1u << i)) c++;
	for (int i = 1; i <= POWER_NUM; i++)  if (s_state.gens & (1u << i)) c++;
	for (int i = 1; i <= 32; i++)         if (s_state.sidekicks & (1ull << i)) c++;
	return c;
}
