#include "hs_cd.h"
#include "hs_irq.h"

#include <string.h>

typedef volatile unsigned int vu32;

#define CD_BASE      0x88060000u
#define CD_DSP_ADDR  (*(vu32 *)(CD_BASE + 0x04u))
#define CD_DSP_DATA  (*(vu32 *)(CD_BASE + 0x08u))
#define CD_DSP_EXEC  (*(vu32 *)(CD_BASE + 0x0Cu))
#define CD_CTRL0     (*(vu32 *)(CD_BASE + 0x40u))
#define CD_CTRL1     (*(vu32 *)(CD_BASE + 0x44u))
#define CD_SEEK_MIN  (*(vu32 *)(CD_BASE + 0x48u))
#define CD_SEEK_SEC  (*(vu32 *)(CD_BASE + 0x4Cu))
#define CD_SEEK_FRM  (*(vu32 *)(CD_BASE + 0x50u))
#define CD_BUF_START (*(vu32 *)(CD_BASE + 0x60u))
#define CD_BUF_END   (*(vu32 *)(CD_BASE + 0x64u))
#define CD_BUF_PTR   (*(vu32 *)(CD_BASE + 0x68u))
#define CD_SECSIZE   (*(vu32 *)(CD_BASE + 0x6Cu))

#define DSP_SPEED       0x020u
#define DSP_DISC_ID     0x030u
#define DSP_DATA_HI     0x07Cu
#define DSP_DATA_LO     0x07Du
#define DSP_FRAME_FOUND 0x307u

#define CD_RAW_SECTOR   2352u
#define CD_HEADER_BYTES 16u
#define CD_PREGAP       150u

/* 128-sector ring buffer (~301 KB) — plenty of headroom for audio ISR + prefetch. */
#define CD_RING_FRAMES   128u
#define CD_MARGIN_FRAMES 16u
#define CD_HIGH_FRAMES   (CD_RING_FRAMES - CD_MARGIN_FRAMES)
#define CD_LOW_FRAMES    (CD_RING_FRAMES / 2u)

#define CD_RING_BYTES    (CD_RING_FRAMES * CD_RAW_SECTOR)
#define CD_MARGIN_BYTES  (CD_MARGIN_FRAMES * CD_RAW_SECTOR)
#define CD_HIGH_BYTES    (CD_HIGH_FRAMES * CD_RAW_SECTOR)
#define CD_LOW_BYTES     (CD_LOW_FRAMES * CD_RAW_SECTOR)

static uint8_t s_cd_ring[CD_RING_BYTES] __attribute__((aligned(4)));

static int s_stream_on = 0;
static volatile int s_stream_parked = 1;
static uint32_t s_stream_lba = 0;
static volatile uint32_t s_produced = 0;
static volatile uint32_t s_consumed = 0;
static volatile uint32_t s_last_ptr = 0;
static volatile int s_servo_lost = 0;

static uint32_t s_sectors_read = 0;
static uint32_t s_seeks = 0;

static uint32_t to_uncached(const void *p)
{
	return ((uint32_t)(uintptr_t)p & 0x1FFFFFFFu) | 0xA0000000u;
}

static void dsp_write(uint32_t addr, uint32_t data)
{
	unsigned int state = hs_irq_disable();
	CD_DSP_ADDR = addr;
	CD_DSP_DATA = data;
	CD_DSP_EXEC = 0;
	hs_irq_restore(state);
}

static uint32_t dsp_read(uint32_t addr)
{
	unsigned int state = hs_irq_disable();
	uint32_t data;
	CD_DSP_ADDR = addr;
	CD_DSP_EXEC = 1;
	data = CD_DSP_DATA;
	hs_irq_restore(state);
	return data;
}

static uint32_t dec2bcd(uint32_t v)
{
	return ((v / 10u) << 4) | (v % 10u);
}

static void seek_to(uint32_t lba)
{
	uint32_t abs_sec = lba + CD_PREGAP;
	CD_SEEK_MIN = dec2bcd(abs_sec / (60u * 75u));
	CD_SEEK_SEC = dec2bcd((abs_sec / 75u) % 60u);
	CD_SEEK_FRM = dec2bcd(abs_sec % 75u);
}

static void servo_advance(void)
{
	uint32_t ptr = CD_BUF_PTR;
	uint32_t moved = ptr - s_last_ptr;

	if (ptr < s_last_ptr)
		moved += CD_RING_BYTES;

	if (moved > CD_MARGIN_BYTES)
		s_servo_lost = 1;

	s_produced += moved;
	s_last_ptr = ptr;

	if (s_stream_on && !s_stream_parked &&
	    (s_produced - s_consumed) >= CD_HIGH_BYTES)
	{
		CD_CTRL1 = 0x04u;
		s_stream_parked = 1;
	}
}

static void cd_servo_isr(void)
{
	dsp_write(DSP_FRAME_FOUND, 0);
	if (s_stream_on)
		servo_advance();
}

static void servo_poll(void)
{
	unsigned int state = hs_irq_disable();
	servo_advance();
	hs_irq_restore(state);
}

static void stream_arm(uint32_t lba)
{
	CD_CTRL1 = 0x04u;
	seek_to(lba);
	dsp_write(DSP_FRAME_FOUND, 0);

	CD_BUF_PTR = CD_BUF_START;
	s_last_ptr = CD_BUF_START;
	s_produced = 0;
	s_consumed = 0;
	s_stream_lba = lba;
	s_stream_on = 1;
	s_stream_parked = 0;
	s_servo_lost = 0;
	s_seeks++;

	CD_CTRL1 = 0;
}

static void stream_resume(void)
{
	seek_to(s_stream_lba + s_produced / CD_RAW_SECTOR);
	s_stream_parked = 0;
	CD_CTRL1 = 0;
}

int hs_cd_init(void)
{
	uint32_t ring = to_uncached(s_cd_ring);

	CD_CTRL1     = 0x04u;
	CD_CTRL0     = 0;
	CD_SECSIZE   = CD_RAW_SECTOR;
	CD_BUF_START = ring;
	CD_BUF_END   = ring + CD_RING_BYTES - 1u;
	CD_BUF_PTR   = ring;

	dsp_write(DSP_SPEED, 2u); /* 4x */

	hs_irq_set_handler(HS_IRQ_CDSERVO, cd_servo_isr);

	dsp_write(DSP_DISC_ID, 0);
	return (int)((dsp_read(DSP_DATA_HI) << 8) | dsp_read(DSP_DATA_LO));
}

void hs_cd_park(void)
{
	unsigned int state = hs_irq_disable();
	CD_CTRL1 = 0x04u;
	s_stream_parked = 1;
	hs_irq_restore(state);
}

int hs_cd_read(uint32_t lba, void *dst, uint32_t count)
{
	uint8_t *out = (uint8_t *)dst;
	uint32_t base = to_uncached(s_cd_ring);

	while (count != 0u)
	{
		uint32_t guard = 0;
		unsigned int state;

		for (;;)
		{
			state = hs_irq_disable();

			if (!s_stream_on || lba != s_stream_lba + s_consumed / CD_RAW_SECTOR)
				stream_arm(lba);
			else
				servo_advance();

			if (s_servo_lost ||
			    (s_produced - s_consumed) > (CD_RING_BYTES - CD_RAW_SECTOR))
			{
				stream_arm(lba);
				hs_irq_restore(state);
				continue;
			}

			if ((s_produced - s_consumed) >= CD_RAW_SECTOR)
			{
				hs_irq_restore(state);
				break;
			}

			if (s_stream_parked)
				stream_resume();
			hs_irq_restore(state);

			if (++guard > 8000000u)
			{
				CD_CTRL1 = 0x04u;
				s_stream_on = 0;
				s_stream_parked = 1;
				return -1;
			}

			servo_poll();
		}

		memcpy(out,
		       (const void *)(uintptr_t)(base + (s_consumed % CD_RING_BYTES) + CD_HEADER_BYTES),
		       HS_CD_SECTOR_SIZE);
		out += HS_CD_SECTOR_SIZE;
		s_consumed += CD_RAW_SECTOR;
		s_sectors_read++;
		lba++;
		count--;

		if (s_stream_parked && (s_produced - s_consumed) <= CD_LOW_BYTES)
		{
			state = hs_irq_disable();
			if (s_stream_parked)
				stream_resume();
			hs_irq_restore(state);
		}
	}

	return 0;
}

uint32_t hs_cd_sectors_read(void) { return s_sectors_read; }
uint32_t hs_cd_seeks(void)        { return s_seeks; }
