#include "hs_input.h"
#include "hs_irq.h"
#include "hs_timer.h"

typedef volatile unsigned int vu32;

#define I2C_BASE        0x88130000u
#define I2C_MODE_CTRL   (*(vu32 *)(I2C_BASE + 0x20u))
#define I2C_INT_STATUS  (*(vu32 *)(I2C_BASE + 0x24u))
#define I2C_RATE_SETUP  (*(vu32 *)(I2C_BASE + 0x28u))
#define I2C_SLAVE_ADDR  (*(vu32 *)(I2C_BASE + 0x2Cu))
#define I2C_DATA_ADDR   (*(vu32 *)(I2C_BASE + 0x30u))
#define I2C_RX_DATA     (*(vu32 *)(I2C_BASE + 0x38u))

#define I2C_CLK_CONF    (*(vu32 *)0x88210094u)
#define I2C_IFACE_SEL   (*(vu32 *)0x88200004u)

#define TFT_GPIO_DATA   (*(vu32 *)0x88200014u)
#define TFT_GPIO_OUTEN  (*(vu32 *)0x88200018u)
#define TFT_GPIO_PULLUP (*(vu32 *)0x8820001Cu)
#define TFT_GPIO_PULLDN (*(vu32 *)0x88200020u)

#define CLK_EN          0x00000001u
#define RST_DIS         0x00000002u
#define PORT_SEL        0x00000001u

#define M_START8        0x00000001u
#define M_RX            0x00000040u
#define INT_FLAG        0x00000001u

#define PAD_ADDR        0xA8u
#define HS_I2C_RATE     0x258u
#define HS_I2C_SPINS    120000u
#define HS_STICK_DEAD   36

/* =========================================================================
 * Real Mattel HyperScan BIOS Gamepad Callbacks (0xA00008F0..0xA0000914)
 * Verified by disassembling BIOS 0xA0018C1C..0xA00195A8:
 *   0xA00008F0 -> pad_config(num_pads, port_mask) : configures I2C + ports
 *   0xA00008FC -> pad_read()                      : waits/validates last scan,
 *                                                   kicks off next vec 39 scan,
 *                                                   returns bios_pad_entry_t*
 *   0xA0000914 -> pad_is_ready()                  : 1 when vec 39 scan idle
 * Always restore r28 (_gp) immediately after each BIOS call.
 * ========================================================================= */
typedef struct
{
	uint32_t btn_flags; /* [15:0] = buttons (raw[0]|raw[1]<<8), [31:24] = status (0xFF=invalid) */
	uint32_t axes;      /* [7:0]  = axisY (raw[2]), [15:8] = axisX (raw[3]) */
} bios_pad_entry_t;

static void bios_pad_config(int num_pads, uint32_t port_mask)
{
	((void (*)(int, uint32_t))0xA00008F0u)(num_pads, port_mask);
	__asm__ volatile("la r28, _gp");
}

static const bios_pad_entry_t *bios_pad_read(void)
{
	const bios_pad_entry_t *ret = ((const bios_pad_entry_t *(*)(void))0xA00008FCu)();
	__asm__ volatile("la r28, _gp");
	return ret;
}

static int bios_pad_is_ready(void)
{
	int ret = ((int (*)(void))0xA0000914u)();
	__asm__ volatile("la r28, _gp");
	return ret;
}

static hs_pad_t s_pads[2];
static bool s_xmas_latched = false;
static bool s_use_bios = false;
static uint32_t s_bios_scan_ms = 0;
static uint8_t s_pad_miss_streak[2] = { 0, 0 };

static void clear_pad_state(hs_pad_t *p)
{
	p->buttons = 0;
	p->pressed = 0;
	p->released = 0;
	p->dpad = 0;
	p->dpad_pressed = 0;
	p->ax = 0;
	p->ay = 0;
	p->ok = false;
}

static void decode_pad(hs_pad_t *p, const uint8_t *raw)
{
	uint16_t b = (uint16_t)raw[0] | ((uint16_t)raw[1] << 8);
	int x, y;
	uint8_t d = 0;

	p->pressed  = (uint16_t)(b & ~p->buttons);
	p->released = (uint16_t)(~b & p->buttons);
	p->buttons  = b;

	/* Axes come back centered at 0x7F and reversed (higher = left/up). */
	x = 0x7F - (int)raw[3];
	y = 0x7F - (int)raw[2];
	p->ax = (int16_t)x;
	p->ay = (int16_t)y;

	if (x < -HS_STICK_DEAD) d |= HS_DPAD_LEFT;
	if (x >  HS_STICK_DEAD) d |= HS_DPAD_RIGHT;
	if (y < -HS_STICK_DEAD) d |= HS_DPAD_UP;
	if (y >  HS_STICK_DEAD) d |= HS_DPAD_DOWN;

	p->dpad_pressed = (uint8_t)(d & ~p->dpad);
	p->dpad = d;
}

bool hs_input_is_idle(void)
{
	return !s_use_bios || (bios_pad_is_ready() != 0);
}

/* Wait until the BIOS vec 39 I2C scan completes (up to ~17 ms for 2 pads on real silicon). */
void hs_input_wait_idle(uint32_t max_ms)
{
	if (!s_use_bios)
		return;
	uint32_t start = hs_timer_ms();
	uint32_t spins = 0;
	while (!bios_pad_is_ready())
	{
		if ((uint32_t)(hs_timer_ms() - start) >= max_ms)
			break;
		if (++spins > 2000000u)
			break;
	}
}

static void bios_pad_restart(void)
{
	I2C_CLK_CONF   = CLK_EN | RST_DIS;
	I2C_IFACE_SEL |= PORT_SEL;
	I2C_INT_STATUS = INT_FLAG;
	hs_irq_unmask(HS_IRQ_I2C);
	bios_pad_config(2, 0x3u);
	s_bios_scan_ms = hs_timer_ms();
}

/* =========================================================================
 * Fallback pure-polled I2C driver (BIOS-less MAME --quickload mode only)
 * ========================================================================= */
static int i2c_read8_quickload(unsigned int reg, unsigned int *out)
{
	unsigned int spins = HS_I2C_SPINS;
	I2C_INT_STATUS = INT_FLAG;
	I2C_DATA_ADDR  = reg;
	I2C_MODE_CTRL  = M_RX | M_START8;

	while ((I2C_INT_STATUS & INT_FLAG) == 0u)
	{
		if (--spins == 0u)
		{
			I2C_INT_STATUS = INT_FLAG;
			return -1;
		}
	}

	I2C_INT_STATUS = INT_FLAG;
	*out = I2C_RX_DATA & 0xFFu;
	return 0;
}

static bool packet_valid(const uint8_t *raw)
{
	if (raw[0] == 0xFFu && raw[1] == 0xFFu && raw[2] == 0xFFu && raw[3] == 0xFFu)
		return false;
	if (raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0x00u && raw[3] == 0x00u && raw[4] == 0x00u)
		return false;
	uint32_t sum = ((uint32_t)raw[0] + (uint32_t)raw[1] + (uint32_t)raw[2] + (uint32_t)raw[3]) * 4u;
	return (raw[4] & 0xFCu) == (sum & 0xFCu);
}

static int pad_read_quickload(unsigned int pad, uint8_t *raw)
{
	unsigned int i, v;
	int rc = 0;

	I2C_RATE_SETUP  = HS_I2C_RATE;
	I2C_SLAVE_ADDR  = PAD_ADDR;
	TFT_GPIO_PULLUP = 0x000FFFFFu;
	TFT_GPIO_PULLDN = 0x00000000u;
	TFT_GPIO_OUTEN  = 0x000FFFFFu;
	TFT_GPIO_DATA  |= (1u << pad);
	for (volatile unsigned int d = 0; d < 80u; d++) { }

	for (i = 0; i < 5u; i++)
	{
		if (i2c_read8_quickload((pad << 4) | i, &v) < 0)
		{
			rc = -1;
			break;
		}
		raw[i] = (uint8_t)v;
	}

	TFT_GPIO_DATA &= ~(1u << pad);
	return rc;
}

int hs_input_init(void)
{
	s_pad_miss_streak[0] = 0;
	s_pad_miss_streak[1] = 0;

	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < 5; i++)
			s_pads[p].raw[i] = (i == 2 || i == 3) ? 0x7Fu : 0u;
		clear_pad_state(&s_pads[p]);
	}

	s_use_bios = false;
	if (hs_irq_has_bios() &&
	    *(const volatile uint32_t *)0xA00008F0u != 0u &&
	    *(const volatile uint32_t *)0xA00008FCu != 0u &&
	    *(const volatile uint32_t *)0xA0000914u != 0u)
	{
		s_use_bios = true;
		bios_pad_restart();

		/* Prime the first BIOS vec 39 scan and wait up to 35 ms for completion. */
		(void)bios_pad_read();
		s_bios_scan_ms = hs_timer_ms();
		hs_input_wait_idle(35u);
		return hs_input_poll();
	}

	/* Quickload fallback (no BIOS resident in SDRAM) */
	hs_irq_mask(HS_IRQ_I2C);
	I2C_CLK_CONF    = CLK_EN | RST_DIS;
	I2C_IFACE_SEL  |= PORT_SEL;
	I2C_RATE_SETUP  = HS_I2C_RATE;
	I2C_SLAVE_ADDR  = PAD_ADDR;
	I2C_INT_STATUS  = INT_FLAG;
	TFT_GPIO_OUTEN  = 0x000FFFFFu;
	TFT_GPIO_PULLUP = 0x000FFFFFu;
	TFT_GPIO_PULLDN = 0x00000000u;
	TFT_GPIO_DATA   = 0;

	return hs_input_poll();
}

int hs_input_poll(void)
{
	int ok = 0;

	if (s_use_bios)
	{
		uint32_t now = hs_timer_ms();

		/* Non-blocking check: let Mattel's BIOS vec 39 I2C ISR finish all 10 bytes
		 * asynchronously (~17 ms on real silicon, <0.1 ms in Flick) without blocking
		 * or starving SPU audio. Only recover if genuinely stuck not-ready for >= 350 ms
		 * consecutively (never immediately after a fade/transition pause). */
		static uint32_t s_not_ready_since_ms = 0;
		if (!bios_pad_is_ready())
		{
			if (s_not_ready_since_ms == 0u)
			{
				s_not_ready_since_ms = now ? now : 1u;
			}
			else if ((uint32_t)(now - s_not_ready_since_ms) >= 350u)
			{
				bios_pad_restart();
				(void)bios_pad_read();
				s_bios_scan_ms = now;
				s_not_ready_since_ms = 0u;
			}
			return s_pads[0].ok ? 0 : -1;
		}
		s_not_ready_since_ms = 0u;

		/* Harvest the completed, checksum-verified scan AND kick off the next async scan. */
		const bios_pad_entry_t *entries = bios_pad_read();
		s_bios_scan_ms = now;
		if (!entries)
			return s_pads[0].ok ? 0 : -1;

		for (int p = 0; p < 2; p++)
		{
			uint32_t bf   = entries[p].btn_flags;
			uint32_t axes = entries[p].axes;
			uint8_t status = (uint8_t)(bf >> 24);

			if (status == 0xFFu)
			{
				if (s_pads[p].ok && ++s_pad_miss_streak[p] < 4u)
				{
					s_pads[p].pressed = 0;
					s_pads[p].released = 0;
					s_pads[p].dpad_pressed = 0;
					if (p == 0)
						ok = 1;
					continue;
				}
				clear_pad_state(&s_pads[p]);
				continue;
			}

			uint8_t raw[5];
			raw[0] = (uint8_t)(bf & 0xFFu);
			raw[1] = (uint8_t)((bf >> 8) & 0xFFu);
			raw[2] = (uint8_t)(axes & 0xFFu);
			raw[3] = (uint8_t)((axes >> 8) & 0xFFu);
			raw[4] = status;

			s_pad_miss_streak[p] = 0;
			for (int i = 0; i < 5; i++)
				s_pads[p].raw[i] = raw[i];
			decode_pad(&s_pads[p], raw);
			s_pads[p].ok = true;
			if (p == 0)
				ok = 1;
		}
		return ok ? 0 : -1;
	}

	/* Quickload fallback: canonical 10-transaction read of both controllers */
	for (int p = 0; p < 2; p++)
	{
		uint8_t raw[5];
		int rc = pad_read_quickload((unsigned int)p, raw);
		if (rc < 0 || !packet_valid(raw))
		{
			clear_pad_state(&s_pads[p]);
			continue;
		}
		for (int i = 0; i < 5; i++)
			s_pads[p].raw[i] = raw[i];
		decode_pad(&s_pads[p], raw);
		s_pads[p].ok = true;
		if (p == 0)
			ok = 1;
	}

	return ok ? 0 : -1;
}

const hs_pad_t *hs_input_pad(int idx)
{
	if (idx < 0 || idx > 1)
		idx = 0;
	return &s_pads[idx];
}

bool hs_input_sample_xmas_boot(void)
{
	if (s_xmas_latched)
		return true;
	hs_input_poll();
	if (s_pads[0].ok &&
	    (s_pads[0].buttons & (HS_BTN_RED | HS_BTN_GREEN)) == (HS_BTN_RED | HS_BTN_GREEN))
	{
		s_xmas_latched = true;
	}
	return s_xmas_latched;
}

bool hs_input_check_xmas_boot(void)
{
	/* Poll repeatedly over ~250 ms during startup so holding Red + Green
	 * during boot is reliably detected on console, MAME, and Flick. */
	for (int i = 0; i < 10; i++)
	{
		if (hs_input_sample_xmas_boot())
			break;
		if (i < 9)
			hs_timer_delay_ms(25);
	}
	return s_xmas_latched;
}

bool hs_input_xmas_boot_latched(void)
{
	return s_xmas_latched;
}
