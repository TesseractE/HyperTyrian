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
#define M_ACK8          0x00000008u
#define M_RX            0x00000040u

#define INT_FLAG        0x00000001u
#define INT_EN          0x00000002u

#define PAD_ADDR        0x54u
#define HS_I2C_RATE     0x258u /* 600: standard HyperScan controller I2C rate (score-sdk & 2DK) */
#define HS_I2C_SPINS    300000u
#define HS_STICK_DEAD   36

static hs_pad_t s_pads[2];
static volatile unsigned int s_i2c_done = 0;
static bool s_xmas_latched = false;

static void i2c_isr(void)
{
	I2C_INT_STATUS = INT_EN | INT_FLAG;
	s_i2c_done = 1;
}

static void pad_select(unsigned int pad, int on)
{
	if (on)
		TFT_GPIO_DATA |= (1u << pad);
	else
		TFT_GPIO_DATA &= ~(1u << pad);
}

static int i2c_read8(unsigned int reg, unsigned int *out)
{
	unsigned int spins = HS_I2C_SPINS;

	s_i2c_done = 0;
	I2C_INT_STATUS = INT_EN | INT_FLAG;
	I2C_DATA_ADDR  = reg;
	I2C_MODE_CTRL  = M_RX | M_START8;

	for (;;)
	{
		if (s_i2c_done)
			break;
		if (I2C_INT_STATUS & INT_FLAG)
			break;
		if (I2C_MODE_CTRL & M_ACK8)
			break;
		if (--spins == 0)
			return -1;
	}

	I2C_INT_STATUS = INT_EN | INT_FLAG;
	*out = I2C_RX_DATA & 0xFFu;
	return 0;
}

static int pad_read(unsigned int pad, uint8_t *raw)
{
	unsigned int i, v;
	int rc = 0;

	I2C_SLAVE_ADDR = PAD_ADDR;
	pad_select(pad, 1);

	for (i = 0; i < 5u; i++)
	{
		/* Pad 0 uses reg 0..4 (compatible with hardware, MAME, Flick).
		 * Pad 1 uses reg 0x10..0x14 (MAME/Flick decode port=(reg>>4)&0xF,
		 * while real hardware ignores upper bits after TFT GPIO select). */
		unsigned int reg = (pad << 4) | i;
		if (i2c_read8(reg, &v) < 0)
		{
			rc = -1;
			break;
		}
		raw[i] = (uint8_t)v;
	}

	pad_select(pad, 0);
	return rc;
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
	I2C_CLK_CONF   = CLK_EN | RST_DIS;
	I2C_IFACE_SEL |= PORT_SEL;
	I2C_RATE_SETUP = HS_I2C_RATE;
	I2C_SLAVE_ADDR = PAD_ADDR;
	I2C_INT_STATUS = INT_EN;

	hs_irq_set_handler(HS_IRQ_I2C, i2c_isr);

	TFT_GPIO_OUTEN  = 0x000FFFFFu;
	TFT_GPIO_PULLUP = 0x000FFFFFu;
	TFT_GPIO_PULLDN = 0x00000000u;
	TFT_GPIO_DATA   = 0;

	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < 5; i++)
			s_pads[p].raw[i] = (i == 2 || i == 3) ? 0x7Fu : 0u;
		s_pads[p].buttons = 0;
		s_pads[p].pressed = 0;
		s_pads[p].released = 0;
		s_pads[p].dpad = 0;
		s_pads[p].dpad_pressed = 0;
		s_pads[p].ax = 0;
		s_pads[p].ay = 0;
		s_pads[p].ok = false;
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
		if (pad_read((unsigned int)p, raw) < 0)
		{
			s_pads[p].pressed = 0;
			s_pads[p].released = 0;
			s_pads[p].dpad_pressed = 0;
			s_pads[p].ok = false;
			if (p == 1)
				s_pad2_retry_ms = now + 1000u;
			continue;
		}
		/* Validate disconnected pad 2 (0xFF all bytes on real hardware) */
		if (p == 1 && raw[0] == 0xFF && raw[1] == 0xFF && raw[2] == 0xFF && raw[3] == 0xFF)
		{
			s_pads[p].buttons = 0;
			s_pads[p].pressed = 0;
			s_pads[p].released = 0;
			s_pads[p].dpad = 0;
			s_pads[p].dpad_pressed = 0;
			s_pads[p].ax = 0;
			s_pads[p].ay = 0;
			s_pads[p].ok = false;
			s_pad2_retry_ms = now + 1000u;
			continue;
		}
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
