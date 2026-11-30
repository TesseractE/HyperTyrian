#ifndef HS_AUDIO_H
#define HS_AUDIO_H

#include <stdint.h>

typedef void (*hs_audio_cb_t)(void *userdata, uint8_t *stream, int bytes);

uint32_t hs_audio_init(uint32_t want_hz, hs_audio_cb_t cb, void *userdata);
void hs_audio_shutdown(void);
void hs_audio_pause(int pause_on);
uint32_t hs_audio_lock(void);
void hs_audio_unlock(uint32_t state);
uint32_t hs_audio_rate(void);
uint32_t hs_audio_fills(void);
uint32_t hs_audio_ms_since_isr(void);
void hs_audio_irq_suspend(void);
void hs_audio_irq_resume(void);
void hs_audio_resync(void);
int  hs_audio_irq_pending(void);

#endif /* HS_AUDIO_H */
