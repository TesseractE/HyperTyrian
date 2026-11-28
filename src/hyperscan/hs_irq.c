#include "hs_irq.h"
#include "hs_memmap.h"

#define EXCPVEC_APP   0xA0090000u
#define PSR_IE        0x00000001u
#define CR_SETTLE     "nop\n\tnop\n\tnop\n\tnop\n\tnop"

static hs_irq_handler_t s_handlers[HS_IRQ_VECTORS];
static unsigned int s_counts[HS_IRQ_VECTORS];

extern void hs_uart_puts(const char *s);
extern void hs_uart_puthex(unsigned int v);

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

void hs_irq_init(void)
{
	unsigned int i, psr;

	for (i = 0; i < HS_IRQ_VECTORS; i++)
	{
		s_handlers[i] = 0;
		s_counts[i] = 0;
	}

	hs_irq_set_vecbase(EXCPVEC_APP);

	__asm__ __volatile__("mfcr %0, cr0" : "=r"(psr));
	psr |= PSR_IE;
	__asm__ __volatile__("mtcr %0, cr0\n\t" CR_SETTLE : : "r"(psr));
}

void hs_irq_set_handler(unsigned int vec, hs_irq_handler_t fn)
{
	if (vec < HS_IRQ_VECTORS)
	{
		unsigned int s = hs_irq_disable();
		s_handlers[vec] = fn;
		hs_irq_restore(s);
	}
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
