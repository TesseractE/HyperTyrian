#ifndef HS_TIMER_H
#define HS_TIMER_H

#include <stdint.h>

#define HS_TIMER_HZ  1000u  /* Logical 1 ms resolution (backed by hardware counter) */

void hs_timer_init(void);
void hs_timer_shutdown(void);
uint32_t hs_timer_ticks(void);
uint32_t hs_timer_ms(void);
void hs_timer_delay_ms(uint32_t ms);

#endif /* HS_TIMER_H */
