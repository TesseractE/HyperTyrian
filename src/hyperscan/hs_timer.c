#include "hs_timer.h"
#include "hs_irq.h"

typedef volatile unsigned int vu32;

#define P_TIMER_CLK_SEL        (*(vu32 *)0x882100E4u)
#define P_TIMER5_CLK_CONF      (*(vu32 *)0x88210080u)
#define P_TIMER5_MODE_CTRL     (*(vu32 *)0x88165000u)
#define P_TIMER5_CCP_CTRL      (*(vu32 *)0x88165004u)
#define P_TIMER5_PRELOAD       (*(vu32 *)0x88165008u)
#define P_TIMER5_COUNT_DATA    (*(vu32 *)0x88165010u)

#define C_TIMER_CLK_EN         0x00000001u
#define C_TIMER_RST_DIS        0x00000002u
#define C_TIMER5_CLK_32K       0x00002000u
#define C_TIMER_INT_FLAG       0x04000000u
#define C_TIMER_INT_EN         0x08000000u
#define C_TIMER_CTRL_EN        0x80000000u
#define C_TIMER_MODE_TIMER     0x00000000u

/* Default BIOS prescaler: 27 MHz / (14 + 1) = 1.8 MHz -> 1800 ticks per 1 ms. */
#define DEFAULT_TIMER_DIV      14u

#define MODE_RUN               (C_TIMER_CTRL_EN | C_TIMER_INT_EN)

/* Incremented once per Timer 5 wrap (~36 ms) by timer5_chain_vec in hs_isr.s.
 * Using a ~36 ms wrap instead of 1 ms ensures a ~20-25 ms audio_isr() with IRQs
 * disabled can NEVER lose ticks on real 108 MHz hardware, while reading
 * P_TIMER5_COUNT_DATA directly gives exact 1 ms resolution with zero drift! */
volatile uint32_t hs_timer_ticks_raw = 0;

static uint32_t s_ticks_per_ms = 1800u;
static uint32_t s_period_ms    = 36u;
static uint32_t s_period       = 64800u;
static uint32_t s_preload      = 0x10000u - 64800u;
static uint32_t s_last_ms      = 0;

void hs_timer_init(void)
{
	hs_timer_ticks_raw = 0;
	s_last_ms = 0;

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
	s_ticks_per_ms = clk_hz / 1000u;
	if (s_ticks_per_ms == 0u)
		s_ticks_per_ms = 1u;

	/* Choose the largest whole-ms period fitting safely in 16 bits (<= 65000 ticks).
	 * At 1.8 MHz (BIOS default): 36 ms * 1800 = 64800 ticks (exact!).
	 * At 1.0 MHz (div=26):       65 ms * 1000 = 65000 ticks (exact!). */
	s_period_ms = 65000u / s_ticks_per_ms;
	if (s_period_ms == 0u)
		s_period_ms = 1u;
	s_period  = s_period_ms * s_ticks_per_ms;
	s_preload = 0x10000u - s_period;

	P_TIMER5_CLK_CONF  = C_TIMER_CLK_EN | C_TIMER_RST_DIS;
	P_TIMER5_CCP_CTRL  = C_TIMER_MODE_TIMER;
	P_TIMER5_PRELOAD   = s_preload;

	hs_irq_hook_timer5();

	P_TIMER5_MODE_CTRL = MODE_RUN | C_TIMER_INT_FLAG;
}

void hs_timer_shutdown(void)
{
	P_TIMER5_CLK_CONF  = 0;
	P_TIMER5_MODE_CTRL = C_TIMER_INT_FLAG;
	P_TIMER5_MODE_CTRL = 0;
}

uint32_t hs_timer_ms(void)
{
	unsigned int st = hs_irq_disable();
	uint32_t wraps = hs_timer_ticks_raw;
	uint32_t cnt   = P_TIMER5_COUNT_DATA & 0xFFFFu;
	uint32_t ctrl  = P_TIMER5_MODE_CTRL;

	/* If Timer 5 wrapped just before or while IRQs were masked, re-read the
	 * counter and account for the pending wrap so time never jumps backwards. */
	if ((ctrl & C_TIMER_INT_FLAG) != 0u)
	{
		cnt = P_TIMER5_COUNT_DATA & 0xFFFFu;
		wraps++;
	}

	uint32_t sub = (cnt >= s_preload) ? (cnt - s_preload) : 0u;
	if (sub >= s_period)
		sub = s_period - 1u;

	uint32_t ms = wraps * s_period_ms + (sub / s_ticks_per_ms);
	if ((int32_t)(ms - s_last_ms) < 0)
		ms = s_last_ms;
	else
		s_last_ms = ms;

	hs_irq_restore(st);
	return ms;
}

uint32_t hs_timer_ticks(void)
{
	return hs_timer_ms();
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
