#include "hs_irq.h"
#include "hs_memmap.h"

#include <stdint.h>

typedef volatile unsigned int vu32;

#define EXCPVEC_BIOS     0xA0000000u
#define EXCPVEC_APP      0xA0090000u
#define BIOS_VEC_TABLE   ((vu32 *)0xA0000200u)
#define BIOS_ISO_OPEN_EP (*(const vu32 *)0xA000089Cu)

#define P_INT_MASK_CTRL1 (*(vu32 *)0x880A0020u)
#define P_INT_MASK_CTRL2 (*(vu32 *)0x880A0024u)

#define PSR_IE           0x00000001u
#define CR_SETTLE        "nop\n\tnop\n\tnop\n\tnop\n\tnop"

extern const unsigned int hs_save_reg_vec_insn;
extern const unsigned int hs_timer5_vec_insn;
extern volatile unsigned int hs_bios_timer_chain_insn;

static hs_irq_handler_t s_handlers[HS_IRQ_VECTORS];
static unsigned int s_counts[HS_IRQ_VECTORS];
static unsigned int s_saved_bios_vec[HS_IRQ_VECTORS];
static int s_has_bios = 0;

extern void hs_uart_puts(const char *s);
extern void hs_uart_puthex(unsigned int v);

void hs_cache_sync_all(void)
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

void hs_cache_wb_drain(void)
{
	__asm__ __volatile__(
		"cache 0x1A, [r0, 0]\n\t" CR_SETTLE
		: : : "memory"
	);
}

void hs_dcache_invalidate_range(const volatile void *addr, size_t len)
{
	if (!addr || len == 0)
		return;

	/* 16-byte line step covers both 16-byte and 32-byte S+Core 7 cache lines. */
	uintptr_t start = (uintptr_t)addr & ~(uintptr_t)15u;
	uintptr_t end   = ((uintptr_t)addr + len + 15u) & ~(uintptr_t)15u;

	hs_cache_wb_drain();
	for (uintptr_t p = start; p < end; p += 16u)
	{
		__asm__ __volatile__(
			"cache 0x0A, [%0, 0]\n\t" CR_SETTLE
			: : "r"(p) : "memory"
		);
	}
}

void hs_irq_dispatch(unsigned int cp0_cause)
{
	unsigned int vec = (cp0_cause >> 18) & 0x3Fu;
	hs_irq_handler_t fn = s_handlers[vec];

	s_counts[vec]++;
	if (fn)
		fn();
}

void hs_fault_handler(unsigned int ecr, unsigned int epc)
{
	volatile unsigned int *trace = (volatile unsigned int *)HS_TRACE_BASE;
	trace[0] = 0xFA000000u | (ecr & 0x00FFFFFFu);
	trace[1] = epc;

	hs_uart_puts("\n[HS FAULT] ECR=");
	hs_uart_puthex(ecr);
	hs_uart_puts(" EPC=");
	hs_uart_puthex(epc);
	hs_uart_puts("\n");

	for (;;) { }
}

void hs_irq_set_vecbase(unsigned int base)
{
	__asm__ __volatile__("mtcr %0, cr3\n\t" CR_SETTLE : : "r"(base));
}

int hs_irq_has_bios(void)
{
	return s_has_bios;
}

void hs_irq_mask(unsigned int vec)
{
	if (vec < 24u || vec >= HS_IRQ_VECTORS)
		return;
	unsigned int src = 63u - vec;
	unsigned int st = hs_irq_disable();
	if (src < 32u)
		P_INT_MASK_CTRL1 |= (1u << src);
	else
		P_INT_MASK_CTRL2 |= (1u << (src - 32u));
	hs_irq_restore(st);
}

void hs_irq_unmask(unsigned int vec)
{
	if (vec < 24u || vec >= HS_IRQ_VECTORS)
		return;
	unsigned int src = 63u - vec;
	unsigned int bit = 1u << (src & 31u);
	__asm__ __volatile__("" : "+r"(bit));
	unsigned int st = hs_irq_disable();
	if (src < 32u)
		P_INT_MASK_CTRL1 &= ~bit;
	else
		P_INT_MASK_CTRL2 &= ~bit;
	hs_irq_restore(st);
}

void hs_irq_init(void)
{
	unsigned int i, psr;

	for (i = 0; i < HS_IRQ_VECTORS; i++)
	{
		s_handlers[i] = 0;
		s_counts[i] = 0;
		s_saved_bios_vec[i] = 0;
	}

	/* Detect whether the HyperScan BIOS is resident at 0xA0000000.
	 * On real SPG290 silicon, hardware interrupt vectors are fixed at
	 * 0xA00001FC..0xA0000300 (cr3 relocation is ignored/broken on hardware),
	 * and keeping BIOS vectors intact preserves real-hardware CDServo & USB ISRs. */
	unsigned int v0 = BIOS_VEC_TABLE[0];
	if (((v0 & 0xF8008000u) == 0x88008000u) && (BIOS_ISO_OPEN_EP != 0u))
	{
		s_has_bios = 1;
		for (i = 24u; i < HS_IRQ_VECTORS; i++)
			s_saved_bios_vec[i] = BIOS_VEC_TABLE[i];
	}
	else
	{
		/* Quickload without BIOS: point EXCPVEC to our own vector table. */
		s_has_bios = 0;
		hs_irq_set_vecbase(EXCPVEC_APP);
	}

	__asm__ __volatile__("mfcr %0, cr0" : "=r"(psr));
	psr |= PSR_IE;
	__asm__ __volatile__("mtcr %0, cr0\n\t" CR_SETTLE : : "r"(psr));
}

void hs_irq_set_handler(unsigned int vec, hs_irq_handler_t fn)
{
	if (vec < 24u || vec >= HS_IRQ_VECTORS)
		return;

	unsigned int st = hs_irq_disable();
	unsigned int m1 = P_INT_MASK_CTRL1;
	unsigned int m2 = P_INT_MASK_CTRL2;
	P_INT_MASK_CTRL1 = 0xFFFFFFFFu;
	P_INT_MASK_CTRL2 = 0xFFFFFFFFu;

	s_handlers[vec] = fn;

	if (s_has_bios)
	{
		if (fn)
			BIOS_VEC_TABLE[vec] = hs_save_reg_vec_insn;
		else if (s_saved_bios_vec[vec])
			BIOS_VEC_TABLE[vec] = s_saved_bios_vec[vec];
		hs_cache_sync_all();
	}

	P_INT_MASK_CTRL1 = m1;
	P_INT_MASK_CTRL2 = m2;
	hs_irq_restore(st);

	if (fn)
		hs_irq_unmask(vec);
}

void hs_irq_hook_timer5(void)
{
	unsigned int st = hs_irq_disable();
	unsigned int m1 = P_INT_MASK_CTRL1;
	unsigned int m2 = P_INT_MASK_CTRL2;
	P_INT_MASK_CTRL1 = 0xFFFFFFFFu;
	P_INT_MASK_CTRL2 = 0xFFFFFFFFu;

	if (s_has_bios)
	{
		/* Save BIOS INT_TIMER jump word into our chain trampoline,
		 * then redirect fixed BIOS vec 56 to timer5_chain_vec. */
		if (s_saved_bios_vec[HS_IRQ_TIMER] != 0u)
			hs_bios_timer_chain_insn = s_saved_bios_vec[HS_IRQ_TIMER];
		BIOS_VEC_TABLE[HS_IRQ_TIMER] = hs_timer5_vec_insn;
		hs_cache_sync_all();
	}

	P_INT_MASK_CTRL1 = m1;
	P_INT_MASK_CTRL2 = m2;
	hs_irq_restore(st);

	hs_irq_unmask(HS_IRQ_TIMER);
}

unsigned int hs_irq_disable(void)
{
	unsigned int psr;

	__asm__ __volatile__("mfcr %0, cr0" : "=r"(psr));
	__asm__ __volatile__("mtcr %0, cr0\n\t" CR_SETTLE : : "r"(psr & ~PSR_IE));
	return psr;
}

void hs_irq_restore(unsigned int state)
{
	unsigned int psr;

	__asm__ __volatile__("mfcr %0, cr0" : "=r"(psr));
	psr = (psr & ~PSR_IE) | (state & PSR_IE);
	__asm__ __volatile__("mtcr %0, cr0\n\t" CR_SETTLE : : "r"(psr));
}

unsigned int hs_irq_count(unsigned int vec)
{
	return (vec < HS_IRQ_VECTORS) ? s_counts[vec] : 0u;
}
