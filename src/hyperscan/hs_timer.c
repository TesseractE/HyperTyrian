#include "hs_timer.h"
#include "hs_irq.h"

typedef volatile unsigned int vu32;

#define P_TIMER_CLK_SEL        (*(vu32 *)0x882100E4u)
#define P_TIMER5_CLK_CONF      (*(vu32 *)0x88210080u)
#define P_TIMER5_MODE_CTRL     (*(vu32 *)0x88165000u)
#define P_TIMER5_CCP_CTRL      (*(vu32 *)0x88165004u)
#define P_TIMER5_PRELOAD       (*(vu32 *)0x88165008u)

#define C_TIMER_CLK_EN         0x00000001u
#define C_TIMER_RST_DIS        0x00000002u
#define C_TIMER5_CLK_32K       0x00002000u
#define C_TIMER_INT_FLAG       0x04000000u
#define C_TIMER_INT_EN         0x08000000u
#define C_TIMER_CTRL_EN        0x80000000u
#define C_TIMER_MODE_TIMER     0x00000000u

/* Default BIOS prescaler: 27 MHz / (14 + 1) = 1.8 MHz -> 9000 ticks per 5 ms. */
#define DEFAULT_TIMER_DIV      14u

#define MODE_RUN               (C_TIMER_CTRL_EN | C_TIMER_INT_EN)

/* Incremented directly by timer5_chain_vec in hs_isr.s */
volatile uint32_t hs_timer_ticks_raw = 0;

void hs_timer_init(void)
{
	hs_timer_ticks_raw = 0;

	/* NEVER stop or modify Timers 0..4 — the HyperScan BIOS uses Timer 0 & 1
	 * at 1000 Hz (P_TIMER_CLK_SEL divider = 14 -> 1.8 MHz) for real-hardware
	 * CDServo optical tracking and USB host timing. Use Timer 5 exclusively. */
	P_TIMER5_CLK_CONF  = 0;
	P_TIMER5_MODE_CTRL = C_TIMER_INT_FLAG;
	P_TIMER5_MODE_CTRL = 0;

	/* Preserve the active BIOS prescaler in bits [7:0]; only initialize it if 0
	 * (e.g. emulator quickload without BIOS). Clear C_TIMER5_CLK_32K so Timer 5
	 * uses the 27 MHz prescaled clock. */
	uint32_t clk_sel = P_TIMER_CLK_SEL;
	uint32_t div = clk_sel & 0xFFu;
	if (div == 0u)
	{
		div = DEFAULT_TIMER_DIV;
		clk_sel = (clk_sel & ~0xFFu) | div;
	}
	clk_sel &= ~C_TIMER5_CLK_32K;
	P_TIMER_CLK_SEL = clk_sel;

	uint32_t clk_hz = 27000000u / (div + 1u);
	uint32_t period = clk_hz / HS_TIMER_HZ;
	if (period == 0u)
		period = 1u;
	if (period > 0xFFFFu)
		period = 0xFFFFu;

	P_TIMER5_CLK_CONF  = C_TIMER_CLK_EN | C_TIMER_RST_DIS;
	P_TIMER5_CCP_CTRL  = C_TIMER_MODE_TIMER;
	P_TIMER5_PRELOAD   = 0x10000u - period;

	hs_irq_hook_timer5();

	P_TIMER5_MODE_CTRL = MODE_RUN | C_TIMER_INT_FLAG;
}

void hs_timer_shutdown(void)
{
	P_TIMER5_CLK_CONF  = 0;
	P_TIMER5_MODE_CTRL = C_TIMER_INT_FLAG;
	P_TIMER5_MODE_CTRL = 0;
}

uint32_t hs_timer_ticks(void)
{
	return hs_timer_ticks_raw;
}

uint32_t hs_timer_ms(void)
{
	return hs_timer_ticks_raw * (1000u / HS_TIMER_HZ);
}

void hs_timer_delay_ms(uint32_t ms)
{
	if (ms == 0)
		return;
	uint32_t start = hs_timer_ms();
	uint32_t guard = 0;
	while ((uint32_t)(hs_timer_ms() - start) < ms)
	{
		if (++guard > 50000000u)
			break;
	}
}
