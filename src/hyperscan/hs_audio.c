#include "hs_audio.h"
#include "hs_irq.h"
#include "hs_timer.h"

#include <string.h>

typedef volatile unsigned int vu32;
typedef uint32_t __attribute__((__may_alias__)) audio_u32;

#define P_DAC_CLK_CONF       (*(vu32 *)0x8821003Cu)
#define P_SPU_CH_ENABLE      (*(vu32 *)0x88051000u)
#define P_SPU_MAIN_VOLUME    (*(vu32 *)0x88051004u)
#define P_DAC_MODE_CTRL2     (*(vu32 *)0x88051034u)
#define P_DAC_SAMPLE_CLK     (*(vu32 *)0x88051064u)
#define P_DAC_FIFOBA_LOW     (*(vu32 *)0x88051080u)
#define P_DAC_FIFOBA_HIGH    (*(vu32 *)0x88051084u)
#define P_DAC_INT_STATUS     (*(vu32 *)0x88051088u)
#define P_DAC_MODE_CTRL1     (*(vu32 *)0x88051474u)
#define P_DAC_BUFFER_SA      (*(vu32 *)0x88070054u)

#define DAC_CLK_HZ           27000000u

#define DAC_SIZE_8K          0x0003u
#define DAC_STEREO           0x0004u
#define DAC_ENABLE           0x4000u
#define DAC_IRQ              0x8000u

#define DAC_MODE             (DAC_STEREO | DAC_SIZE_8K)
#define DAC_ARM              (DAC_ENABLE | DAC_MODE)
#define DAC_ACK              (DAC_IRQ | DAC_ENABLE | DAC_MODE)

#define DAC_VOLSEL_FULL      (3u << 6)
#define DAC_MODE_CTRL2       (0x0608u | DAC_VOLSEL_FULL | 0x1003u)

#define FIFO_FRAMES          2048u
#define HALF_FRAMES          (FIFO_FRAMES / 2u) /* 1024 stereo frames per half */
#define HALF_WORDS           (HALF_FRAMES * 2u)

#define PCM_SILENCE          0x8000u
#define PCM_SILENCE32        0x80008000u

static uint16_t s_fifo[FIFO_FRAMES * 2u] __attribute__((aligned(4)));
static int16_t  s_mono_buf[HALF_FRAMES] __attribute__((aligned(4)));

static hs_audio_cb_t s_cb = 0;
static void *s_userdata = 0;
static volatile int s_paused = 1;
static volatile int s_audio_active = 0;
static volatile int s_irq_suspend_depth = 0;
static uint32_t s_irq_suspend_start_ms = 0;
static uint32_t s_last_isr_ms = 0;
static int s_fill_half = 0;
static uint32_t s_out_rate = 0;
static volatile uint32_t s_fills = 0;

static void dac_reset_phase_locked(void)
{
	/* Write-1-to-clear any latched DAC_IRQ before disarming & resetting DMA phase. */
	P_DAC_INT_STATUS = DAC_IRQ;
	P_DAC_INT_STATUS = 0;
	P_DAC_MODE_CTRL2 = 0;

	audio_u32 *f32 = (audio_u32 *)s_fifo;
	for (uint32_t i = 0; i < FIFO_FRAMES; i++)
		f32[i] = PCM_SILENCE32;
	hs_cache_wb_drain();

	uint32_t fifo_addr = ((uint32_t)(uintptr_t)s_fifo & 0x1FFFFFFFu) | 0xA0000000u;
	P_DAC_BUFFER_SA   = 0;
	P_DAC_FIFOBA_LOW  = fifo_addr;
	P_DAC_FIFOBA_HIGH = fifo_addr >> 16;
	s_fill_half       = 0;
	s_last_isr_ms     = hs_timer_ms();

	P_DAC_INT_STATUS  = DAC_ARM;
	P_DAC_MODE_CTRL2  = DAC_MODE_CTRL2;
}

static void audio_isr(void)
{
	if ((P_DAC_INT_STATUS & DAC_IRQ) == 0u)
		return;

	uint32_t now = hs_timer_ms();
	/* At 11025 Hz, one half-buffer is 92.88 ms. With hardware-accurate Timer 5,
	 * if >= 115 ms elapsed since the last fill, a half-buffer flip was missed and
	 * s_fill_half could be inverted -> re-align hardware DMA immediately! */
	if (s_fills > 0u && (uint32_t)(now - s_last_isr_ms) >= 115u)
	{
		dac_reset_phase_locked();
		s_fills++;
		return;
	}
	s_last_isr_ms = now;

	P_DAC_INT_STATUS = DAC_ACK;

	audio_u32 *out32 = (audio_u32 *)&s_fifo[s_fill_half * (int)HALF_WORDS];

	if (s_paused || !s_cb)
	{
		for (uint32_t i = 0; i < HALF_FRAMES; i++)
			out32[i] = PCM_SILENCE32;
	}
	else
	{
		s_cb(s_userdata, (uint8_t *)s_mono_buf, (int)(HALF_FRAMES * sizeof(int16_t)));
		for (uint32_t i = 0; i < HALF_FRAMES; i++)
		{
			uint32_t u = (uint32_t)(uint16_t)((int32_t)s_mono_buf[i] + 32768);
			out32[i] = u | (u << 16);
		}
	}

	hs_cache_wb_drain();
	s_fills++;
	s_fill_half ^= 1;
}

uint32_t hs_audio_init(uint32_t want_hz, hs_audio_cb_t cb, void *userdata)
{
	if (want_hz < 8000u || want_hz > 44100u)
		want_hz = 11025u;

	uint32_t div = DAC_CLK_HZ / want_hz;
	if (div == 0)
		return 0;
	div -= 1u;
	s_out_rate = DAC_CLK_HZ / (div + 1u);

	s_cb = cb;
	s_userdata = userdata;
	s_paused = 1;
	s_fills = 0;
	s_irq_suspend_depth = 0;

	audio_u32 *f32 = (audio_u32 *)s_fifo;
	for (uint32_t i = 0; i < FIFO_FRAMES; i++)
		f32[i] = PCM_SILENCE32;
	hs_cache_wb_drain();

	P_DAC_CLK_CONF    = 0x03u; /* C_DAC_CLK_EN | C_DAC_RST_DIS */
	P_SPU_CH_ENABLE   = 0;
	P_SPU_MAIN_VOLUME = 0x7Fu;
	P_DAC_INT_STATUS  = 0;
	P_DAC_MODE_CTRL2  = 0;
	P_DAC_MODE_CTRL1 &= ~3u; /* unmute left/right DAC */

	uint32_t fifo_addr = ((uint32_t)(uintptr_t)s_fifo & 0x1FFFFFFFu) | 0xA0000000u;
	P_DAC_BUFFER_SA   = 0;
	P_DAC_FIFOBA_LOW  = fifo_addr;
	P_DAC_FIFOBA_HIGH = fifo_addr >> 16;
	P_DAC_SAMPLE_CLK  = div;

	hs_irq_set_handler(HS_IRQ_SPU, audio_isr);

	s_fill_half = 0;
	s_last_isr_ms = hs_timer_ms();
	s_audio_active = 1;
	P_DAC_INT_STATUS  = DAC_ARM;
	P_DAC_MODE_CTRL2  = DAC_MODE_CTRL2;

	return s_out_rate;
}

void hs_audio_resync(void)
{
	if (!s_audio_active)
		return;

	/* Re-align hardware DAC DMA read pointer with s_fill_half = 0 so a delayed or
	 * missed half-buffer IRQ (e.g. during an RFID card read or USB save) can NEVER
	 * leave software writing into the half currently being played ("burbley" audio). */
	unsigned int state = hs_irq_disable();
	dac_reset_phase_locked();
	hs_irq_restore(state);
}

void hs_audio_shutdown(void)
{
	s_audio_active = 0;
	s_irq_suspend_depth = 0;
	P_DAC_INT_STATUS = 0;
	P_DAC_MODE_CTRL2 = 0;
	hs_irq_set_handler(HS_IRQ_SPU, 0);
	s_cb = 0;
	s_paused = 1;
	s_out_rate = 0;
}

void hs_audio_pause(int pause_on)
{
	unsigned int state = hs_irq_disable();
	s_paused = pause_on ? 1 : 0;
	hs_irq_restore(state);
}

uint32_t hs_audio_lock(void)
{
	return (uint32_t)hs_irq_disable();
}

void hs_audio_unlock(uint32_t state)
{
	hs_irq_restore((unsigned int)state);
}

uint32_t hs_audio_rate(void)
{
	return s_out_rate;
}

uint32_t hs_audio_fills(void)
{
	return s_fills;
}

uint32_t hs_audio_ms_since_isr(void)
{
	if (!s_audio_active || s_fills == 0u)
		return 0u;
	return hs_timer_ms() - s_last_isr_ms;
}

int hs_audio_irq_pending(void)
{
	if (!s_audio_active)
		return 0;
	return (P_DAC_INT_STATUS & DAC_IRQ) != 0u;
}

void hs_audio_irq_suspend(void)
{
	if (!s_audio_active)
		return;
	if (++s_irq_suspend_depth == 1)
	{
		s_irq_suspend_start_ms = hs_timer_ms();
		hs_irq_mask(HS_IRQ_SPU);
	}
}

void hs_audio_irq_resume(void)
{
	if (!s_audio_active)
		return;
	if (s_irq_suspend_depth > 0 && --s_irq_suspend_depth == 0)
	{
		uint32_t now = hs_timer_ms();
		uint32_t suspend_dt = now - s_irq_suspend_start_ms;
		uint32_t isr_gap    = now - s_last_isr_ms;
		/* If a hardware half-buffer boundary passed while SPU IRQ was masked
		 * (DAC_IRQ already latched), or suspend/gap was long, reset DAC phase
		 * unconditionally BEFORE unmasking SPU IRQ so audio never burbles! */
		if ((P_DAC_INT_STATUS & DAC_IRQ) != 0u ||
		    suspend_dt >= 40u ||
		    (s_fills > 0u && isr_gap >= 85u))
			hs_audio_resync();
		hs_irq_unmask(HS_IRQ_SPU);
	}
}
