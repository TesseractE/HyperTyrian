#include "hs_input.h"
#include "hs_irq.h"
#include "hs_audio.h"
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
#define DEV_IFACE_SEL   (*(vu32 *)0x88200000u)
#define I2C_IFACE_SEL   (*(vu32 *)0x88200004u)

#define TFT_GPIO_DATA   (*(vu32 *)0x88200014u)
#define TFT_GPIO_OUTEN  (*(vu32 *)0x88200018u)
#define TFT_GPIO_PULLUP (*(vu32 *)0x8820001Cu)
#define TFT_GPIO_PULLDN (*(vu32 *)0x88200020u)

#define UART_SEL_MASK   0x01000000u

#define CLK_EN          0x00000001u
#define RST_DIS         0x00000002u
#define PORT_SEL        0x00000001u

#define M_START8        0x00000001u
#define M_RX            0x00000040u

#define INT_FLAG        0x00000001u

/* Exact real-hardware HyperScan BIOS values (verified at BIOS 0xA0018EAC..0xA0018FE0
 * and 0xA0019464..0xA00195A8): 8-bit slave ID 0xA8 (0x54 << 1), rate divider 0x258 (600). */
#define PAD_ADDR        0xA8u
#define HS_I2C_RATE     0x258u
#define HS_I2C_SPINS    120000u
#define HS_STICK_DEAD   36

/* Real HyperScan controller MCU wake/settle delays after TFT_GPIO select/deselect
 * (~120 us on select at 108 MHz so idle controllers wake cleanly even without stick motion). */
#define PAD_SELECT_DELAY_SPINS   1600u
#define PAD_RELEASE_DELAY_SPINS   300u

static hs_pad_t s_pads[2];
static bool s_xmas_latched = false;
static uint8_t s_pad_miss_streak[2] = { 0, 0 };

static void i2c_hw_reset(void)
{
	hs_irq_mask(HS_IRQ_I2C);
	I2C_CLK_CONF = CLK_EN;
	for (volatile unsigned int d = 0; d < 64u; d++) { }
	I2C_CLK_CONF   = CLK_EN | RST_DIS;
	I2C_IFACE_SEL |= PORT_SEL;
	I2C_RATE_SETUP = HS_I2C_RATE;
	I2C_SLAVE_ADDR = PAD_ADDR;
	I2C_INT_STATUS = INT_FLAG;
}

static void pad_select(unsigned int pad, int on, uint32_t *saved_dev_sel)
{
	if (on)
	{
		/* Real BIOS (0xA0019464) ALWAYS clears DEV_IFACE_SEL (0x88200000) before
		 * driving TFT_GPIO_DATA; preserve UART bit and restore on deselect. */
		*saved_dev_sel = DEV_IFACE_SEL;
		DEV_IFACE_SEL  = (*saved_dev_sel) & UART_SEL_MASK;
	}

	TFT_GPIO_PULLUP = 0x000FFFFFu;
	TFT_GPIO_PULLDN = 0x00000000u;
	TFT_GPIO_OUTEN  = 0x000FFFFFu;

	if (on)
	{
		TFT_GPIO_DATA |= (1u << pad);
		for (volatile unsigned int d = 0; d < PAD_SELECT_DELAY_SPINS; d++) { }
	}
	else
	{
		TFT_GPIO_DATA &= ~(1u << pad);
		for (volatile unsigned int d = 0; d < PAD_RELEASE_DELAY_SPINS; d++) { }
		DEV_IFACE_SEL = *saved_dev_sel;
	}
}

static int i2c_read8(unsigned int reg, unsigned int *out)
{
	unsigned int spins = HS_I2C_SPINS;

	/* Pure polled I2C transfer (INT_EN = 0 so BIOS vec 39 I2C ISR never fires and
	 * steals INT_FLAG; verified identical to USBLoaderCD on real HyperScan, Flick, MAME). */
	I2C_INT_STATUS = INT_FLAG;
	I2C_DATA_ADDR  = reg;
	I2C_MODE_CTRL  = M_RX | M_START8;

	while ((I2C_INT_STATUS & INT_FLAG) == 0u)
	{
		if (--spins == 0u)
		{
			i2c_hw_reset();
			return -1;
		}
	}

	I2C_INT_STATUS = INT_FLAG;
	*out = I2C_RX_DATA & 0xFFu;
	return 0;
}

static bool packet_valid(const uint8_t *raw)
{
	/* Reject bus-idle / unplugged patterns */
	if (raw[0] == 0xFFu && raw[1] == 0xFFu && raw[2] == 0xFFu && raw[3] == 0xFFu)
		return false;
	if (raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0x00u && raw[3] == 0x00u && raw[4] == 0x00u)
		return false;

	/* Verify HyperScan controller hardware checksum in byte 4 bits [7:2]
	 * (matches BIOS 0xA0019298..0xA0019398, MAME, and Flick). */
	uint32_t sum = ((uint32_t)raw[0] + (uint32_t)raw[1] + (uint32_t)raw[2] + (uint32_t)raw[3]) * 4u;
	return (raw[4] & 0xFCu) == (sum & 0xFCu);
}

static int pad_read(unsigned int pad, uint8_t *raw)
{
	unsigned int i, v;
	int rc = 0;
	uint32_t saved_dev_sel = 0;

	/* Suspend SPU audio IRQ during the ~1.5 ms I2C transaction so ~15 ms OPL2 synthesis
	 * cannot stall or corrupt an in-flight controller packet on real hardware. */
	hs_audio_irq_suspend();

	I2C_RATE_SETUP = HS_I2C_RATE;
	I2C_SLAVE_ADDR = PAD_ADDR;
	pad_select(pad, 1, &saved_dev_sel);

	for (i = 0; i < 5u; i++)
	{
		/* Matches HyperScan BIOS (I2C_DADR = (pad << 4) | i), MAME, and Flick. */
		unsigned int reg = (pad << 4) | i;
		if (i2c_read8(reg, &v) < 0)
		{
			rc = -1;
			break;
		}
		raw[i] = (uint8_t)v;
	}

	pad_select(pad, 0, &saved_dev_sel);
	hs_audio_irq_resume();

	return rc;
}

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

int hs_input_init(void)
{
	hs_irq_mask(HS_IRQ_I2C);
	I2C_CLK_CONF   = CLK_EN | RST_DIS;
	I2C_IFACE_SEL |= PORT_SEL;
	I2C_RATE_SETUP = HS_I2C_RATE;
	I2C_SLAVE_ADDR = PAD_ADDR;
	I2C_INT_STATUS = INT_FLAG;

	uint32_t saved_dev_sel = DEV_IFACE_SEL;
	DEV_IFACE_SEL   = saved_dev_sel & UART_SEL_MASK;
	TFT_GPIO_OUTEN  = 0x000FFFFFu;
	TFT_GPIO_PULLUP = 0x000FFFFFu;
	TFT_GPIO_PULLDN = 0x00000000u;
	TFT_GPIO_DATA   = 0;
	DEV_IFACE_SEL   = saved_dev_sel;

	s_pad_miss_streak[0] = 0;
	s_pad_miss_streak[1] = 0;

	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < 5; i++)
			s_pads[p].raw[i] = (i == 2 || i == 3) ? 0x7Fu : 0u;
		clear_pad_state(&s_pads[p]);
	}

	return hs_input_poll();
}

static uint32_t s_pad2_retry_ms = 0;

int hs_input_poll(void)
{
	int ok = 0;
	uint32_t now = hs_timer_ms();

	for (int p = 0; p < 2; p++)
	{
		if (p == 1 && !s_pads[1].ok && s_pad2_retry_ms != 0 && (int32_t)(now - s_pad2_retry_ms) < 0)
			continue;

		uint8_t raw[5];
		int rc = pad_read((unsigned int)p, raw);

		/* Retry Pad 0 once immediately on a transient checksum miss. */
		if (p == 0 && (rc < 0 || !packet_valid(raw)))
			rc = pad_read(0u, raw);

		if (rc < 0 || !packet_valid(raw))
		{
			if (p == 0 && s_pads[0].ok && ++s_pad_miss_streak[0] < 4u)
			{
				/* Hold last known good Pad 0 state across brief bus hiccups. */
				s_pads[0].pressed = 0;
				s_pads[0].released = 0;
				s_pads[0].dpad_pressed = 0;
				ok = 1;
				continue;
			}
			clear_pad_state(&s_pads[p]);
			if (p == 1)
				s_pad2_retry_ms = now + 4000u;
			continue;
		}

		s_pad_miss_streak[p] = 0;
		for (int i = 0; i < 5; i++)
			s_pads[p].raw[i] = raw[i];
		decode_pad(&s_pads[p], raw);
		s_pads[p].ok = true;
		if (p == 1)
			s_pad2_retry_ms = 0;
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
