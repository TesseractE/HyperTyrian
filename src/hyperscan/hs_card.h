#ifndef HS_CARD_H
#define HS_CARD_H

#include <stdint.h>
#include <stdbool.h>

#define HS_CARD_GAME_IWL        1u
#define HS_CARD_GAME_BEN10      2u
#define HS_CARD_GAME_XMEN       3u
#define HS_CARD_GAME_MARVEL     4u
#define HS_CARD_GAME_SPIDERMAN  5u

typedef struct
{
	uint16_t game_id;
	uint16_t card_num;
	uint8_t  uid[4];
} hs_card_id_t;

/* Initialize and calibrate bit-banged Topaz RFID reader against Timer 0.
 * Strictly READ-ONLY: never writes to the player's RFID cards. */
void hs_card_init(void);

/* Fast read-only probe: returns true ONLY on a new card tap (debounced until lifted
 * or swapped for a different card). Rate-limited internally so calling every frame is cheap. */
bool hs_card_poll_tap(hs_card_id_t *out_card);

/* Direct read of currently placed card's game_id/card_num (bytes 8..11). */
bool hs_card_read_id(hs_card_id_t *out_card);

/* Adjust idle RFID poll cadence (e.g. 250 ms in shop/menus, 500 ms during active flight). */
void hs_card_set_poll_interval(uint32_t interval_ms);

/* Control the 8 HyperScan RFID reader ring LEDs (bits 0..7) without disturbing RFID antenna bits. */
void hs_card_set_leds(uint8_t mask);

#endif /* HS_CARD_H */
