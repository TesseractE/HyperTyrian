#include "hs_card.h"
#include "hs_irq.h"
#include "hs_timer.h"

#include <string.h>

typedef volatile unsigned int vu32;

#define P_CSI_GPIO_SETUP  (*(vu32 *)0x88200024u)
#define P_CSI_GPIO_INPUT  (*(vu32 *)0x88200068u)

#define GPIO_OE           0x1FFE0000u
#define CARD_PIN          0x00000002u

/* Pulse widths in microseconds centered in MAME/real Topaz carrier windows
 * AND cleanly separated in ratio (~1 : 4.05 : 10.0, bit1/strobe ~0.405) for Flick fast mode:
 *   0-bit  : < 36.9 us    (< 500 clk)     -> 13 us (~210 clk)
 *   1-bit  : 36.9..73.7us (500..999 clk)  -> 54 us (~850 clk)
 *   strobe : 73.7..368.7  (1000..4999clk) -> 135 us (~2100 clk)
 */
#define T_BIT0_US         13u
#define T_BIT1_US         56u
#define T_STROBE_US       115u
#define T_GAP_US          6u

#define CMD_REQA          0x26u
#define CMD_RID           0x78u
#define CMD_READ          0x01u

/* Poll at most every 250 ms in menus / 500 ms in-flight so framerate stays smooth. */
static uint32_t s_poll_interval_ms = 250u;

static uint32_t s_gpio_shadow = GPIO_OE;
static volatile uint32_t s_spin_sink;
static uint32_t s_spins_per_10us = 80u;
static uint8_t s_uid[4];

static uint32_t s_last_poll_ms = 0;
static bool s_card_held = false;
static uint16_t s_last_game_id = 0;
static uint16_t s_last_card_num = 0;

void hs_card_set_poll_interval(uint32_t interval_ms)
{
	if (interval_ms < 100u)
		interval_ms = 100u;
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
	s_gpio_shadow = GPIO_OE;
	P_CSI_GPIO_SETUP = s_gpio_shadow;

	/* Calibrate spin loop against Timer 0 over 16 ticks = 80 ms (at 200 Hz). */
	uint32_t t0 = hs_timer_ticks();
	uint32_t guard = 0;
	while (hs_timer_ticks() == t0 && ++guard < 2000000u)
	{
	}

	t0 = hs_timer_ticks();
	uint32_t iters = 0;
	while ((uint32_t)(hs_timer_ticks() - t0) < 16u && iters < 20000000u)
	{
		spin(256u);
		iters += 256u;
	}

	/* 80 ms = 8000 units of 10 us */
	s_spins_per_10us = (iters + 4000u) / 8000u;
	if (s_spins_per_10us < 10u)
		s_spins_per_10us = 10u;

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
	/* Preamble is fifteen 0 bits followed by a 1 bit; 18 probes catches it cleanly
	 * while minimizing no-card busy-wait overhead. */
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
	P_CSI_GPIO_SETUP = s_gpio_shadow;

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
	s_last_poll_ms = now;

	hs_card_id_t card;
	if (!hs_card_read_id(&card))
	{
		s_card_held = false;
		s_last_game_id = 0;
		s_last_card_num = 0;
		return false;
	}

	if (s_card_held && card.game_id == s_last_game_id && card.card_num == s_last_card_num)
		return false;

	s_card_held = true;
	s_last_game_id = card.game_id;
	s_last_card_num = card.card_num;

	if (out_card)
		*out_card = card;
	return true;
}
