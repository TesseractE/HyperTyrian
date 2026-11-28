#include "hs_timer.h"
#include "hs_irq.h"

typedef volatile unsigned int vu32;

#define P_TIMER_CLK_SEL        (*(vu32 *)0x882100E4u)
#define P_TIMER_CLK_CONF(n)    (*(vu32 *)(0x8821006Cu + (uint32_t)(n) * 4u))
#define P_TIMER_MODE_CTRL(n)   (*(vu32 *)(0x88160000u + (uint32_t)(n) * 0x1000u))
#define P_TIMER_CCP_CTRL(n)    (*(vu32 *)(0x88160004u + (uint32_t)(n) * 0x1000u))
#define P_TIMER_PRELOAD(n)     (*(vu32 *)(0x88160008u + (uint32_t)(n) * 0x1000u))

#define C_TIMER_CLK_EN         0x00000001u
#define C_TIMER_RST_DIS        0x00000002u
#define C_TIMER_INT_FLAG       0x04000000u
#define C_TIMER_INT_EN         0x08000000u
#define C_TIMER_CTRL_EN        0x80000000u
#define C_TIMER_MODE_TIMER     0x00000000u

/* 27 MHz / (215 + 1) = 125 kHz; 125000 / 200 = 625 ticks per 5 ms period. */
#define TIMER_DIV              215u
#define TIMER_CLK_HZ           125000u
#define TIMER_PRELOAD          (0x10000u - (TIMER_CLK_HZ / HS_TIMER_HZ))

#define MODE_RUN               (C_TIMER_CTRL_EN | C_TIMER_INT_EN)
#define MODE_ACK               (MODE_RUN | C_TIMER_INT_FLAG)

static volatile uint32_t s_ticks = 0;

static void timer0_isr(void)
{
	/* All 6 SPG290 timers share IRQ_TIMER (vector 56); only count Timer 0 overflows. */
	if (P_TIMER_MODE_CTRL(0) & C_TIMER_INT_FLAG)
	{
		P_TIMER_MODE_CTRL(0) = MODE_ACK;
		s_ticks++;
	}
	/* Clear any stray flags on Timers 1..5 just in case BIOS left one armed. */
	for (int i = 1; i < 6; i++)
	{
		if (P_TIMER_MODE_CTRL(i) & C_TIMER_INT_FLAG)
			P_TIMER_MODE_CTRL(i) = C_TIMER_INT_FLAG;
	}
}

void hs_timer_init(void)
{
	s_ticks = 0;

	/* Stop all 6 timers first (BIOS may leave Timer 1..5 running). */
	for (int i = 0; i < 6; i++)
	{
		P_TIMER_CLK_CONF(i)  = 0;
		P_TIMER_MODE_CTRL(i) = C_TIMER_INT_FLAG;
		P_TIMER_MODE_CTRL(i) = 0;
	}

	P_TIMER_CLK_SEL      = TIMER_DIV;
	P_TIMER_CCP_CTRL(0)  = C_TIMER_MODE_TIMER;
	P_TIMER_PRELOAD(0)   = TIMER_PRELOAD;

	hs_irq_set_handler(HS_IRQ_TIMER, timer0_isr);

	P_TIMER_MODE_CTRL(0) = MODE_RUN;
	P_TIMER_CLK_CONF(0)  = C_TIMER_CLK_EN | C_TIMER_RST_DIS;
}

void hs_timer_shutdown(void)
{
	P_TIMER_CLK_CONF(0)  = 0;
	P_TIMER_MODE_CTRL(0) = 0;
	hs_irq_set_handler(HS_IRQ_TIMER, 0);
}

uint32_t hs_timer_ticks(void)
{
	return s_ticks;
}

uint32_t hs_timer_ms(void)
{
	return s_ticks * (1000u / HS_TIMER_HZ);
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
