#include "hs_card.h"
#include "hs_irq.h"
#include "hs_audio.h"
#include "hs_input.h"
#include "hs_timer.h"

#include <string.h>

typedef volatile unsigned int vu32;

#define P_DEV_IFACE_SEL   (*(vu32 *)0x88200000u)
#define P_CSI_GPIO_SETUP  (*(vu32 *)0x88200024u)
#define P_CSI_GPIO_PULL   (*(vu32 *)0x88200028u)
#define P_CSI_GPIO_INPUT  (*(vu32 *)0x88200068u)

/* HyperScan BIOS RFID globals (gp = 0xA0045140; verified in BIOS 0xA0019760..0xA001AA90) */
#define BIOS_RFID_CARRIER (*(vu32 *)0xA00413C0u) /* [gp, -15744] */
#define BIOS_RFID_CALIB   (*(vu32 *)0xA00413E8u) /* [gp, -15704] */
#define BIOS_RFID_INREG   (*(vu32 *)0xA00413ECu) /* [gp, -15700] -> 0x88200068 */
#define BIOS_RFID_PULLREG (*(vu32 *)0xA00413F0u) /* [gp, -15696] -> 0x88200028 */

#define GPIO_OE           0x1FFE0000u
#define CARD_PIN          0x00000002u /* Bit 1: 13.56 MHz RFID carrier / TX pulse (active-low pulse) */
#define RFID_PWR_PIN      0x00000004u /* Bit 2: RFID reader antenna power enable */

/* Real HyperScan BIOS RFID callbacks (verified from BIOS callback table 0xA0000830..0xA0000848):
 *   0xA0000830 -> rfid_det()          : REQA + RID + CRC16; returns 0x80000000|uid[0] if present, else 0
 *   0xA000083C -> rfid_get_uid()      : returns 32-bit card UID from last rfid_det()
 *   0xA0000848 -> rfid_read(addr,cnt) : reads cnt bytes from start addr with CRC16 & 16 retries
 * Always restore r28 (_gp) immediately after each BIOS call. */
static uint32_t bios_rfid_det(void)
{
	uint32_t ret = ((uint32_t (*)(void))0xA0000830u)();
	__asm__ volatile("la r28, _gp");
	return ret;
}

static uint32_t bios_rfid_get_uid(void)
{
	uint32_t ret = ((uint32_t (*)(void))0xA000083Cu)();
	__asm__ volatile("la r28, _gp");
	return ret;
}

static const uint8_t *bios_rfid_read(uint8_t start_addr, uint32_t count)
{
	const uint8_t *ret = ((const uint8_t *(*)(uint8_t, uint32_t))0xA0000848u)(start_addr, count);
	__asm__ volatile("la r28, _gp");
	return ret;
}

/* Fallback bit-bang pulse widths for BIOS-less MAME --quickload mode only. */
#define T_BIT0_US         13u
#define T_BIT1_US         56u
#define T_STROBE_US       115u
#define T_GAP_US          6u

#define CMD_REQA          0x26u
#define CMD_RID           0x78u
#define CMD_READ          0x01u

/* Poll at most every 300 ms in menus / 500 ms in-flight so framerate stays smooth. */
static uint32_t s_poll_interval_ms = 300u;

static bool s_use_bios = false;
static uint8_t s_led_mask = 0x55u;
static uint32_t s_led_flash_until_ms = 0;
static uint8_t s_led_phase = 0;

static uint32_t s_gpio_shadow = GPIO_OE;
static volatile uint32_t s_spin_sink;
static uint32_t s_spins_per_10us = 80u;
static uint8_t s_uid[4];

static uint32_t s_last_poll_ms = 0;
static bool s_card_held = false;
static uint16_t s_last_game_id = 0;
static uint16_t s_last_card_num = 0;
static uint8_t s_last_uid[4];

void hs_card_set_leds(uint8_t mask)
{
	s_led_mask = mask;
	/* Match BIOS 0xA001ACE4 exact mask: preserve bits [4:0] (RFID carrier bit 1 &
	 * antenna power bit 2) while writing the 8 reader ring LEDs in bits [12:5]. */
	uint32_t cur = P_CSI_GPIO_SETUP;
	P_CSI_GPIO_SETUP = (cur & 0xE001E01Fu) | ((uint32_t)mask << 5) | GPIO_OE;
}

void hs_card_set_poll_interval(uint32_t interval_ms)
{
	if (interval_ms < 150u)
		interval_ms = 150u;
	s_poll_interval_ms = interval_ms;
}

static void spin(uint32_t n)
{
	while (n--)
		s_spin_sink = n;
}

static void udelay(uint32_t us)
{
	uint32_t n = (us * s_spins_per_10us + 5u) / 10u;
	if (n == 0u)
		n = 1u;
	spin(n);
}

void hs_card_init(void)
{
	s_use_bios = false;
	if (hs_irq_has_bios() &&
	    *(const volatile uint32_t *)0xA0000830u != 0u &&
	    *(const volatile uint32_t *)0xA0000848u != 0u)
	{
		/* Configure CSI GPIO & power up the 13.56 MHz Topaz RFID transceiver
		 * (exact match to BIOS 0xA0019760 + 0xA001A990, timed via our Timer 5
		 * so we never block on BIOS's unregistered Timer 0 callback).
		 * BIOS already calibrated BIOS_RFID_CALIB (0xA00413E8) during power-on;
		 * keep that calibration if valid, otherwise seed a safe default. */
		P_DEV_IFACE_SEL &= ~0x0300u;
		P_CSI_GPIO_PULL  = 1u;
		BIOS_RFID_INREG   = 0x88200068u;
		BIOS_RFID_PULLREG = 0x88200028u;
		if (BIOS_RFID_CALIB == 0u || BIOS_RFID_CALIB > 200u)
			BIOS_RFID_CALIB = 6u;

		/* Power sequence: antenna power (bit 2) -> settle -> carrier (bit 1) -> settle */
		P_CSI_GPIO_SETUP = GPIO_OE | RFID_PWR_PIN;
		BIOS_RFID_CARRIER = 0u;
		hs_timer_delay_ms(15);

		P_CSI_GPIO_SETUP = GPIO_OE | RFID_PWR_PIN | CARD_PIN;
		BIOS_RFID_CARRIER = 1u;
		hs_timer_delay_ms(20);

		s_use_bios = true;
	}
	else
	{
		s_gpio_shadow = GPIO_OE;
		P_CSI_GPIO_SETUP = s_gpio_shadow;

		/* Calibrate spin loop against Timer 5 over 80 ms. */
		const uint32_t cal_ticks = (HS_TIMER_HZ * 80u) / 1000u;
		uint32_t t0 = hs_timer_ticks();
		uint32_t guard = 0;
		while (hs_timer_ticks() == t0 && ++guard < 2000000u)
		{
		}

		t0 = hs_timer_ticks();
		uint32_t iters = 0;
		while ((uint32_t)(hs_timer_ticks() - t0) < cal_ticks && iters < 20000000u)
		{
			spin(256u);
			iters += 256u;
		}

		/* 80 ms = 8000 units of 10 us */
		s_spins_per_10us = (iters + 4000u) / 8000u;
		if (s_spins_per_10us < 10u)
			s_spins_per_10us = 10u;
	}

	/* Light up the HyperScan RFID reader ring LEDs so player sees the scanner is active! */
	s_led_phase = 0;
	s_led_flash_until_ms = 0;
	hs_card_set_leds(0x55u);

	s_last_poll_ms = hs_timer_ms();
	s_card_held = false;
	s_last_game_id = 0;
	s_last_card_num = 0;
}

static void pulse(uint32_t high_us)
{
	P_CSI_GPIO_SETUP = s_gpio_shadow | CARD_PIN;
	udelay(high_us);
	P_CSI_GPIO_SETUP = s_gpio_shadow;
	udelay(T_GAP_US);
}

static void tx_bit(int one)
{
	pulse(one ? T_BIT1_US : T_BIT0_US);
}

static void tx_first(uint8_t b)
{
	for (int i = 0; i < 7; i++)
		tx_bit((b >> i) & 1);
}

static void tx_byte(uint8_t b)
{
	for (int i = 0; i < 8; i++)
		tx_bit((b >> i) & 1);
}

static int rx_bit(void)
{
	int v = (int)(P_CSI_GPIO_INPUT & 1u);
	pulse(T_STROBE_US);
	pulse(T_STROBE_US);
	return v;
}

static int rx_sync(void)
{
	for (int i = 0; i < 18; i++)
	{
		if (rx_bit())
			return 1;
	}
	return 0;
}

static int rx_byte(uint8_t *out)
{
	uint32_t b = 0;
	int parity = 1;

	for (int i = 0; i < 8; i++)
	{
		int v = rx_bit();
		b |= ((uint32_t)v << i);
		parity ^= v;
	}

	int pbit = rx_bit();
	*out = (uint8_t)b;
	return pbit == parity;
}

static uint16_t crc16_topaz(const uint8_t *data, uint32_t len)
{
	uint32_t crc = 0xFFFFu;
	while (len--)
	{
		uint32_t b = *data++;
		b ^= crc & 0xFFu;
		b ^= (b << 4) & 0xFFu;
		crc = (crc >> 8) ^ ((b << 8) & 0xFFFFu) ^ ((b << 3) & 0xFFFFu) ^ (b >> 4);
	}
	return (uint16_t)((~crc) & 0xFFFFu);
}

static void tx_frame(uint8_t cmd, uint8_t addr, uint8_t data)
{
	uint8_t f[7];
	f[0] = cmd;
	f[1] = addr;
	f[2] = data;
	memcpy(f + 3, s_uid, 4);

	uint16_t crc = crc16_topaz(f, 7u);

	tx_first(f[0]);
	for (int i = 1; i < 7; i++)
		tx_byte(f[i]);
	tx_byte((uint8_t)(crc & 0xFFu));
	tx_byte((uint8_t)(crc >> 8));
}

static int card_present(void)
{
	tx_first(CMD_REQA);
	return rx_sync();
}

static int card_identify(void)
{
	uint8_t b[6];
	unsigned int state = hs_irq_disable();

	if (!card_present())
	{
		hs_irq_restore(state);
		return 0;
	}

	tx_frame(CMD_RID, 0, 0);
	if (!rx_sync())
	{
		hs_irq_restore(state);
		return 0;
	}

	for (int i = 0; i < 6; i++)
	{
		if (!rx_byte(&b[i]))
		{
			hs_irq_restore(state);
			return 0;
		}
	}

	hs_irq_restore(state);
	memcpy(s_uid, b + 2, 4);
	return 1;
}

static int card_read_byte(uint8_t addr, uint8_t *out)
{
	uint8_t a, d;
	unsigned int state = hs_irq_disable();
	tx_frame(CMD_READ, addr, 0);
	if (!rx_sync())
	{
		hs_irq_restore(state);
		return 0;
	}
	if (!rx_byte(&a) || !rx_byte(&d))
	{
		hs_irq_restore(state);
		return 0;
	}
	hs_irq_restore(state);
	if (a != addr)
		return 0;
	*out = d;
	return 1;
}

bool hs_card_read_id(hs_card_id_t *out_card)
{
	if (s_use_bios)
	{
		/* Only poll RFID when the async BIOS gamepad scan is already idle so we NEVER
		 * busy-wait 17 ms during gameplay. Split det and read so IRQs breathe between
		 * them, and resync the SPU DAC FIFO after a card read so a delayed half-buffer
		 * IRQ can never invert DAC phase ("burbley" audio). */
		if (!hs_input_is_idle())
			return false;

		uint32_t t0 = hs_timer_ms();
		unsigned int state = hs_irq_disable();
		uint32_t det = bios_rfid_det();
		hs_irq_restore(state);

		if (det == 0u)
			return false;

		state = hs_irq_disable();
		uint32_t uid32 = bios_rfid_get_uid();
		const uint8_t *hdr = bios_rfid_read(8u, 4u);
		hs_irq_restore(state);

		/* Only resync hardware DAC FIFO phase if the read actually stalled long
		 * enough to cross or latch a half-buffer boundary (avoids muting audio
		 * repeatedly if a card stays seated on the reader). */
		if ((uint32_t)(hs_timer_ms() - t0) >= 25u || hs_audio_irq_pending())
			hs_audio_resync();

		if (!hdr)
			return false;

		s_uid[0] = (uint8_t)(uid32 & 0xFFu);
		s_uid[1] = (uint8_t)((uid32 >> 8) & 0xFFu);
		s_uid[2] = (uint8_t)((uid32 >> 16) & 0xFFu);
		s_uid[3] = (uint8_t)((uid32 >> 24) & 0xFFu);

		if (out_card)
		{
			out_card->game_id  = (uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8);
			out_card->card_num = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);
			memcpy(out_card->uid, s_uid, 4);
		}
		return true;
	}

	/* Quickload fallback (no BIOS in SDRAM) */
	P_CSI_GPIO_SETUP = s_gpio_shadow | ((uint32_t)s_led_mask << 5);

	if (!card_identify())
		return false;

	uint8_t hdr[4];
	for (uint8_t i = 0; i < 4; i++)
	{
		if (!card_read_byte((uint8_t)(8u + i), &hdr[i]))
			return false;
	}

	if (out_card)
	{
		out_card->game_id  = (uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8);
		out_card->card_num = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);
		memcpy(out_card->uid, s_uid, 4);
	}
	return true;
}

bool hs_card_poll_tap(hs_card_id_t *out_card)
{
	uint32_t now = hs_timer_ms();
	if ((uint32_t)(now - s_last_poll_ms) < s_poll_interval_ms)
		return false;

	/* Defer until async BIOS gamepad scan is idle so gameplay never stalls waiting on I2C. */
	if (s_use_bios && !hs_input_is_idle())
		return false;

	s_last_poll_ms = now;

	/* Animate HyperScan reader ring LEDs: bright full ring on scan, gentle rotation when ready. */
	if (s_led_flash_until_ms != 0 && (int32_t)(s_led_flash_until_ms - now) > 0)
	{
		hs_card_set_leds(0xFFu);
	}
	else
	{
		s_led_flash_until_ms = 0;
		s_led_phase = (uint8_t)((s_led_phase + 1u) & 7u);
		/* Subtle 2-opposite-LED gentle chase around the 8-LED ring */
		uint8_t pat = (uint8_t)((1u << s_led_phase) | (1u << ((s_led_phase + 4u) & 7u)));
		hs_card_set_leds(pat);
	}

	/* Fast path while a physical card remains seated on the reader: only run the
	 * quick rfid_det() + UID check (~3 ms) so we never stall 70 ms or resync/mute
	 * audio repeatedly while a player leaves a card resting on the scanner. */
	if (s_use_bios && s_card_held)
	{
		unsigned int state = hs_irq_disable();
		uint32_t det = bios_rfid_det();
		uint32_t uid32 = det ? bios_rfid_get_uid() : 0u;
		hs_irq_restore(state);

		if (det == 0u)
		{
			s_card_held = false;
			s_last_game_id = 0;
			s_last_card_num = 0;
			memset(s_last_uid, 0, sizeof(s_last_uid));
			return false;
		}
		if (uid32 != 0u)
		{
			uint8_t u[4] = {
				(uint8_t)(uid32 & 0xFFu),
				(uint8_t)((uid32 >> 8) & 0xFFu),
				(uint8_t)((uid32 >> 16) & 0xFFu),
				(uint8_t)((uid32 >> 24) & 0xFFu)
			};
			if (memcmp(u, s_last_uid, 4) == 0)
				return false;
		}
	}

	hs_card_id_t card;
	if (!hs_card_read_id(&card))
	{
		s_card_held = false;
		s_last_game_id = 0;
		s_last_card_num = 0;
		memset(s_last_uid, 0, sizeof(s_last_uid));
		return false;
	}

	s_last_poll_ms = hs_timer_ms();

	if (s_card_held &&
	    card.game_id == s_last_game_id &&
	    card.card_num == s_last_card_num &&
	    memcmp(card.uid, s_last_uid, 4) == 0)
		return false;

	s_card_held = true;
	s_last_game_id = card.game_id;
	s_last_card_num = card.card_num;
	memcpy(s_last_uid, card.uid, 4);

	/* Resync hardware DAC FIFO once on a freshly tapped card so audio stays locked. */
	if (s_use_bios)
		hs_audio_resync();

	/* Celebrate successful card read with all 8 ring LEDs lit for 1.5 seconds! */
	s_led_flash_until_ms = s_last_poll_ms + 1500u;
	hs_card_set_leds(0xFFu);

	if (out_card)
		*out_card = card;
	return true;
}
