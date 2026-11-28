#ifndef HS_IRQ_H
#define HS_IRQ_H

#define HS_IRQ_VECTORS  64u

#define HS_IRQ_I2C      39u
#define HS_IRQ_PPU      53u
#define HS_IRQ_TIMER    56u
#define HS_IRQ_CDSERVO  60u
#define HS_IRQ_SPU      63u

typedef void (*hs_irq_handler_t)(void);

void hs_irq_init(void);
void hs_irq_set_handler(unsigned int vec, hs_irq_handler_t fn);
unsigned int hs_irq_disable(void);
void hs_irq_restore(unsigned int state);
unsigned int hs_irq_count(unsigned int vec);

/* Temporarily switch EXCPVEC back to BIOS (0xA0000000) or our table (0xA0090000). */
void hs_irq_set_vecbase(unsigned int base);

#endif /* HS_IRQ_H */
