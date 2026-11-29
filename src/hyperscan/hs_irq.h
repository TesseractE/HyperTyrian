#ifndef HS_IRQ_H
#define HS_IRQ_H

#define HS_IRQ_VECTORS  64u

#define HS_IRQ_I2C      39u
#define HS_IRQ_USB      45u
#define HS_IRQ_PPU      53u
#define HS_IRQ_TV       55u
#define HS_IRQ_TIMER    56u
#define HS_IRQ_CDSERVO  60u
#define HS_IRQ_SPU      63u

typedef void (*hs_irq_handler_t)(void);

void hs_irq_init(void);
int  hs_irq_has_bios(void);
void hs_irq_set_handler(unsigned int vec, hs_irq_handler_t fn);
void hs_irq_hook_timer5(void);
void hs_irq_mask(unsigned int vec);
void hs_irq_unmask(unsigned int vec);
void hs_cache_sync_all(void);

unsigned int hs_irq_disable(void);
void hs_irq_restore(unsigned int state);
unsigned int hs_irq_count(unsigned int vec);

void hs_irq_set_vecbase(unsigned int base);

#endif /* HS_IRQ_H */
