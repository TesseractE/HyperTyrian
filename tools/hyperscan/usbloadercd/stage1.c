#include <stdint.h>
#include "stage2_payload.h"

#define STAGE2_ADDR 0xA0C01000u
#define CR_SETTLE   "nop\n\tnop\n\tnop\n\tnop\n\tnop"

static void cache_sync_all(void)
{
	__asm__ __volatile__(
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1F, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x10, [r0, 0]\n\t" CR_SETTLE "\n\t"
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE
		: : : "memory"
	);
}

int main(void)
{
	/* Disable SPG290 hardware watchdog */
	*(volatile uint32_t *)0x88170008u = 0xA0000005u;
	*(volatile uint32_t *)0x88170000u &= ~0x80000000u;
	*(volatile uint32_t *)0x88170008u = 0xA0000005u;

	/* Copy Stage 2 payload to high SDRAM (0xA0C01000) */
	volatile uint8_t *dst = (volatile uint8_t *)STAGE2_ADDR;
	for (uint32_t i = 0; i < stage2_bin_len; i++)
		dst[i] = stage2_bin[i];

	cache_sync_all();

	void (*entry)(void) = (void (*)(void))STAGE2_ADDR;
	entry();
	for (;;) { }
}
