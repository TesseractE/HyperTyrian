#include "hs_video.h"
#include "hs_irq.h"
#include "hs_memmap.h"
#include "hs_timer.h"

#include <stdbool.h>
#include <string.h>

typedef volatile unsigned int vu32;
typedef uint32_t __attribute__((__may_alias__)) fb_u32;

#define P_TV_CLK_CONF      (*(vu32 *)0x88210030u)
#define P_TV_MODE_CTRL     (*(vu32 *)0x88030000u)
#define P_TV_SAT_SETUP     (*(vu32 *)0x88030004u)
#define P_TV_HUE_SETUP     (*(vu32 *)0x88030008u)
#define P_TV_FADE_SETUP    (*(vu32 *)0x8803000Cu)
#define P_TV_INT_CTRL      (*(vu32 *)0x88030040u)
#define P_TV_VIDEODAC_CTRL (*(vu32 *)0x88030050u)
#define P_TV_BUFFER_SA1    (*(vu32 *)0x88070000u)
#define P_TV_BUFFER_SA2    (*(vu32 *)0x88070004u)
#define P_TV_BUFFER_SA3    (*(vu32 *)0x88070008u)
#define P_MIU_PPU_SA1      (*(vu32 *)0x88070044u)
#define P_MIU_PPU_SA2      (*(vu32 *)0x88070048u)
#define P_MIU_PPU_SA3      (*(vu32 *)0x88070064u)
#define P_C2P_SETTING      (*(vu32 *)0x88090000u)
#define P_PTR_SETTING      (*(vu32 *)0x88090004u)
#define P_TV_BUFFER_SEL    (*(vu32 *)0x88090020u)
#define P_P2T_SETTING      (*(vu32 *)0x8809003Cu)
#define P_P2L_SETTING      (*(vu32 *)0x88090040u)
#define P_BUFCTL_SETTING   (*(vu32 *)0x8809004Cu)
#define P_HW4_SETTING      (*(vu32 *)0x88090058u)

#define PPU_BASE           0x88010000u
#define P_PPU_CONTROL      (*(vu32 *)(PPU_BASE + 0x00u))
#define P_PPU_IRQ_CTRL     (*(vu32 *)(PPU_BASE + 0x80u))
#define P_PPU_IRQ_ACK      (*(vu32 *)(PPU_BASE + 0x84u))
#define P_PPU_FB1          (*(vu32 *)(PPU_BASE + 0xC4u))
#define P_PPU_FB2          (*(vu32 *)(PPU_BASE + 0xC8u))
#define P_PPU_FB3          (*(vu32 *)(PPU_BASE + 0xCCu))

#define PPU_IRQ_VBLANK_START 0x01u
#define PPU_IRQ_VBLANK_END   0x02u

#define C_TV_CLK_EN        0x00000001u
#define C_TV_RST_DIS       0x00000002u
#define C_TV_CTRL_EN       0x00001000u
#define C_TV_RGB_MODE      0x00000100u
#define C_TV_INTERLACE     0x00000001u
/* QVGA = 0x00, RGB565 = 0x00, NTSC = 0x00, LE = 0x00 */

static uint16_t *const s_fbs[3] = {
	(uint16_t *)HS_FB0,
	(uint16_t *)HS_FB1,
	(uint16_t *)HS_FB2,
};

static uint32_t s_pal_lo[256];
static uint32_t s_pal_hi[256];
static uint8_t  s_pal_dirty[256];
static uint16_t s_pal_dirty_count = 0;
static uint32_t s_prev_vga[(320u * 200u) / 4u];
static bool     s_fb_dirty_all = true;
static uint32_t s_back = 0;
static uint32_t s_shown = 0;
static volatile uint32_t s_vblanks = 0;

static char s_toast_msg[54];
static uint16_t s_toast_color = 0xFFE0u;
static uint32_t s_toast_expire_ms = 0;

static char s_status_msg[54];
static uint16_t s_status_color = 0xAD55u;

/* Minimal 5x7 uppercase/ASCII bitmap font for hardware status & RFID toast bar. */
static const uint8_t s_font5x7[96][5] = {
	{0x00,0x00,0x00,0x00,0x00}, /* ' ' */
	{0x00,0x00,0x5F,0x00,0x00}, /* '!' */
	{0x00,0x07,0x00,0x07,0x00}, /* '"' */
	{0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
	{0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
	{0x23,0x13,0x08,0x64,0x62}, /* '%' */
	{0x36,0x49,0x55,0x22,0x50}, /* '&' */
	{0x00,0x05,0x03,0x00,0x00}, /* ''' */
	{0x00,0x1C,0x22,0x41,0x00}, /* '(' */
	{0x00,0x41,0x22,0x1C,0x00}, /* ')' */
	{0x14,0x08,0x3E,0x08,0x14}, /* '*' */
	{0x08,0x08,0x3E,0x08,0x08}, /* '+' */
	{0x00,0x50,0x30,0x00,0x00}, /* ',' */
	{0x08,0x08,0x08,0x08,0x08}, /* '-' */
	{0x00,0x60,0x60,0x00,0x00}, /* '.' */
	{0x20,0x10,0x08,0x04,0x02}, /* '/' */
	{0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
	{0x00,0x42,0x7F,0x40,0x00}, /* '1' */
	{0x42,0x61,0x51,0x49,0x46}, /* '2' */
	{0x21,0x41,0x45,0x4B,0x31}, /* '3' */
	{0x18,0x14,0x12,0x7F,0x10}, /* '4' */
	{0x27,0x45,0x45,0x45,0x39}, /* '5' */
	{0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
	{0x01,0x71,0x09,0x05,0x03}, /* '7' */
	{0x36,0x49,0x49,0x49,0x36}, /* '8' */
	{0x06,0x49,0x49,0x29,0x1E}, /* '9' */
	{0x00,0x36,0x36,0x00,0x00}, /* ':' */
	{0x00,0x56,0x36,0x00,0x00}, /* ';' */
	{0x08,0x14,0x22,0x41,0x00}, /* '<' */
	{0x14,0x14,0x14,0x14,0x14}, /* '=' */
	{0x00,0x41,0x22,0x14,0x08}, /* '>' */
	{0x02,0x01,0x51,0x09,0x06}, /* '?' */
	{0x32,0x49,0x79,0x41,0x3E}, /* '@' */
	{0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
	{0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
	{0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
	{0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
	{0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
	{0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
	{0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
	{0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
	{0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
	{0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
	{0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
	{0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
	{0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' */
	{0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
	{0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
	{0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
	{0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
	{0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
	{0x46,0x49,0x49,0x49,0x31}, /* 'S' */
	{0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
	{0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
	{0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
	{0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
	{0x63,0x14,0x08,0x14,0x63}, /* 'X' */
	{0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
	{0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
	{0x00,0x7F,0x41,0x41,0x00}, /* '[' */
	{0x02,0x04,0x08,0x10,0x20}, /* '\' */
	{0x00,0x41,0x41,0x7F,0x00}, /* ']' */
	{0x04,0x02,0x01,0x02,0x04}, /* '^' */
	{0x40,0x40,0x40,0x40,0x40}, /* '_' */
	{0x00,0x01,0x02,0x04,0x00}, /* '`' */
	{0x20,0x54,0x54,0x54,0x78}, /* 'a' */
	{0x7F,0x48,0x44,0x44,0x38}, /* 'b' */
	{0x38,0x44,0x44,0x44,0x20}, /* 'c' */
	{0x38,0x44,0x44,0x48,0x7F}, /* 'd' */
	{0x38,0x54,0x54,0x54,0x18}, /* 'e' */
	{0x08,0x7E,0x09,0x01,0x02}, /* 'f' */
	{0x0C,0x52,0x52,0x52,0x3E}, /* 'g' */
	{0x7F,0x08,0x04,0x04,0x78}, /* 'h' */
	{0x00,0x44,0x7D,0x40,0x00}, /* 'i' */
	{0x20,0x40,0x44,0x3D,0x00}, /* 'j' */
	{0x7F,0x10,0x28,0x44,0x00}, /* 'k' */
	{0x00,0x41,0x7F,0x40,0x00}, /* 'l' */
	{0x7C,0x04,0x18,0x04,0x78}, /* 'm' */
	{0x7C,0x08,0x04,0x04,0x78}, /* 'n' */
	{0x38,0x44,0x44,0x44,0x38}, /* 'o' */
	{0x7C,0x14,0x14,0x14,0x08}, /* 'p' */
	{0x08,0x14,0x14,0x18,0x7C}, /* 'q' */
	{0x7C,0x08,0x04,0x04,0x08}, /* 'r' */
	{0x48,0x54,0x54,0x54,0x20}, /* 's' */
	{0x04,0x3F,0x44,0x40,0x20}, /* 't' */
	{0x3C,0x40,0x40,0x20,0x7C}, /* 'u' */
	{0x1C,0x20,0x40,0x20,0x1C}, /* 'v' */
	{0x3C,0x40,0x30,0x40,0x3C}, /* 'w' */
	{0x44,0x28,0x10,0x28,0x44}, /* 'x' */
	{0x0C,0x50,0x50,0x50,0x3C}, /* 'y' */
	{0x44,0x64,0x54,0x4C,0x44}, /* 'z' */
	{0x00,0x08,0x36,0x41,0x00}, /* '{' */
	{0x00,0x00,0x7F,0x00,0x00}, /* '|' */
	{0x00,0x41,0x36,0x08,0x00}, /* '}' */
	{0x10,0x08,0x08,0x10,0x08}, /* '~' */
	{0x00,0x00,0x00,0x00,0x00},
};

static uint8_t s_bar_dirty = 1;
static bool s_bar_had_toast = false;
static bool s_video_initialized = false;

static bool draw_bottom_bar(uint16_t *fb);

void hs_video_init(void)
{
	/* Shut down BIOS PPU, PPU/TV VBlank interrupts, and PPU->TV BUFCTL coupling
	 * so the HyperScan BIOS stops animating/overwriting our TV framebuffers! */
	hs_irq_mask(HS_IRQ_PPU);
	hs_irq_mask(HS_IRQ_TV);

	P_PPU_IRQ_CTRL  = 0;
	P_PPU_IRQ_ACK   = 0x07u;
	P_TV_INT_CTRL   = 0;
	P_PPU_CONTROL   = 0;
	P_PTR_SETTING   = 0;
	P_P2T_SETTING   = 0;
	P_HW4_SETTING   = 0;
	P_TV_FADE_SETUP = 0;

	/* Repoint PPU output buffer regs away from BIOS 0xA0CF/DF/EF0000 and let
	 * any in-flight PPU DMA line settle before clearing our framebuffers. */
	P_PPU_FB1     = HS_FB0;
	P_PPU_FB2     = HS_FB0;
	P_PPU_FB3     = HS_FB0;
	P_MIU_PPU_SA1 = HS_FB0;
	P_MIU_PPU_SA2 = HS_FB0;
	P_MIU_PPU_SA3 = HS_FB0;
	for (volatile unsigned int wait = 0; wait < 50000u; wait++) { }

	P_TV_CLK_CONF      = C_TV_CLK_EN | C_TV_RST_DIS;
	P_TV_VIDEODAC_CTRL = 0;
	P_TV_MODE_CTRL     = C_TV_CTRL_EN | C_TV_RGB_MODE | C_TV_INTERLACE;

	/* Lock all 3 TVE slots to HS_FB0 and select slot 0 ONCE (like score-sdk Doom).
	 * Writing P_TV_BUFFER_SEL mid-scanline on real SPG290 silicon causes periodic
	 * 1-2 frame black drops; since OpenTyrian fully composites every frame into
	 * VGAScreen RAM first, direct top-to-bottom RGB565 blits into HS_FB0 have zero
	 * sprite flicker, zero black-frame drops, and enable fast dirty-quad skipping. */
	P_TV_BUFFER_SA1 = HS_FB0;
	P_TV_BUFFER_SA2 = HS_FB0;
	P_TV_BUFFER_SA3 = HS_FB0;

	memset(s_fbs[0], 0, HS_FB_BYTES);
	hs_cache_wb_drain();

	s_shown = 0;
	s_back  = 0;
	s_fb_dirty_all = true;
	memset(s_pal_dirty, 0, sizeof(s_pal_dirty));
	s_pal_dirty_count = 0;
	P_TV_BUFFER_SEL = 0;
	P_TV_FADE_SETUP = 0;
	s_video_initialized = true;
}

void hs_video_clear(uint16_t rgb565)
{
	uint32_t pair = (uint32_t)rgb565 | ((uint32_t)rgb565 << 16);
	fb_u32 *d = (fb_u32 *)s_fbs[0];
	unsigned int n = (HS_VIDEO_W * HS_VIDEO_H) / 2u;
	while (n--)
		*d++ = pair;
	s_fb_dirty_all = true;
	s_bar_dirty = 1;
	hs_cache_wb_drain();
}

uint16_t *hs_video_backbuf(void)
{
	return s_fbs[0];
}

void hs_video_set_palette_entry(uint8_t idx, uint8_t r, uint8_t g, uint8_t b)
{
	uint32_t c = (uint32_t)hs_rgb565(r, g, b);
	if (s_pal_lo[idx] != c)
	{
		s_pal_lo[idx] = c;
		s_pal_hi[idx] = c << 16;
		if (!s_pal_dirty[idx])
		{
			s_pal_dirty[idx] = 1;
			s_pal_dirty_count++;
		}
	}
}

void hs_video_draw_text(uint16_t *fb, int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
	if (!s)
		return;
	while (*s && x <= HS_VIDEO_W - 6)
	{
		unsigned char ch = (unsigned char)*s++;
		if (ch < 32 || ch > 127)
			ch = '?';
		const uint8_t *glyph = s_font5x7[ch - 32];
		for (int row = 0; row < 7; row++)
		{
			int py = y + row;
			if (py < 0 || py >= HS_VIDEO_H)
				continue;
			uint16_t *dst = fb + py * HS_VIDEO_W + x;
			uint8_t mask = (uint8_t)(1u << row);
			dst[0] = (glyph[0] & mask) ? fg : bg;
			dst[1] = (glyph[1] & mask) ? fg : bg;
			dst[2] = (glyph[2] & mask) ? fg : bg;
			dst[3] = (glyph[3] & mask) ? fg : bg;
			dst[4] = (glyph[4] & mask) ? fg : bg;
			dst[5] = bg;
		}
		x += 6;
	}
}

void hs_video_toast(const char *msg, uint16_t color565, uint32_t duration_ms)
{
	if (!msg)
	{
		s_toast_msg[0] = '\0';
		s_toast_expire_ms = 0;
		s_bar_dirty = 1;
		if (s_video_initialized && draw_bottom_bar(s_fbs[0]))
			hs_cache_wb_drain();
		return;
	}
	strncpy(s_toast_msg, msg, sizeof(s_toast_msg) - 1);
	s_toast_msg[sizeof(s_toast_msg) - 1] = '\0';
	s_toast_color = color565;
	s_toast_expire_ms = hs_timer_ms() + duration_ms;
	s_bar_had_toast = true;
	s_bar_dirty = 1;
	/* Draw immediately so RFID/command toasts appear even when paused inside waitUntilHasInput() */
	if (s_video_initialized && draw_bottom_bar(s_fbs[0]))
		hs_cache_wb_drain();
}

void hs_video_set_status(const char *msg, uint16_t color565)
{
	if (!msg)
	{
		s_status_msg[0] = '\0';
		s_bar_dirty = 1;
		if (s_video_initialized && draw_bottom_bar(s_fbs[0]))
			hs_cache_wb_drain();
		return;
	}
	strncpy(s_status_msg, msg, sizeof(s_status_msg) - 1);
	s_status_msg[sizeof(s_status_msg) - 1] = '\0';
	s_status_color = color565;
	s_bar_dirty = 1;
	if (s_video_initialized && draw_bottom_bar(s_fbs[0]))
		hs_cache_wb_drain();
}

static bool draw_bottom_bar(uint16_t *fb)
{
	uint32_t now = hs_timer_ms();
	bool toast_active = (s_toast_msg[0] != '\0' && (int32_t)(s_toast_expire_ms - now) > 0);
	if (!toast_active && s_bar_had_toast)
	{
		s_toast_msg[0] = '\0';
		s_bar_had_toast = false;
		s_bar_dirty = 1;
	}

	if (!s_bar_dirty)
		return false;
	s_bar_dirty = 0;

	const char *msg = NULL;
	uint16_t fg = 0xFFFFu;
	uint16_t bg = 0x0000u;

	if (toast_active)
	{
		msg = s_toast_msg;
		fg = s_toast_color;
		bg = 0x0842u; /* subtle dark slate bar */
	}
	else if (s_status_msg[0] != '\0')
	{
		msg = s_status_msg;
		fg = s_status_color;
		bg = 0x0000u;
	}

	uint32_t bg32 = (uint32_t)bg | ((uint32_t)bg << 16);
	fb_u32 *d = (fb_u32 *)(fb + (HS_GAME_Y_OFF + 200) * HS_VIDEO_W);
	unsigned int n = (HS_VIDEO_W * 20u) / 2u;
	while (n--)
		*d++ = bg32;

	if (msg)
	{
		int len = (int)strlen(msg);
		int x = (HS_VIDEO_W - len * 6) / 2;
		if (x < 2)
			x = 2;
		hs_video_draw_text(fb, x, HS_GAME_Y_OFF + 206, msg, fg, bg);
	}
	return true;
}

void hs_video_blit_vga(const uint8_t *src_320x200)
{
	uint16_t *fb = s_fbs[0];
	const uint32_t *pal_lo = s_pal_lo;
	const uint32_t *pal_hi = s_pal_hi;
	fb_u32 *d = (fb_u32 *)(fb + HS_GAME_Y_OFF * HS_VIDEO_W);
	const uint32_t *s32 = (const uint32_t *)src_320x200;
	uint32_t *prev = s_prev_vga;
	unsigned int quads = (320u * 200u) / 8u; /* 8000 iterations of 8 pixels */
	bool wrote = false;

	if (s_fb_dirty_all || s_pal_dirty_count > 32u)
	{
		s_fb_dirty_all = false;
		if (s_pal_dirty_count > 0u)
		{
			memset(s_pal_dirty, 0, sizeof(s_pal_dirty));
			s_pal_dirty_count = 0u;
		}
		wrote = true;
		while (quads--)
		{
			uint32_t w0 = s32[0];
			uint32_t w1 = s32[1];
			s32 += 2;
			prev[0] = w0;
			prev[1] = w1;
			prev += 2;
			d[0] = pal_lo[w0 & 0xFFu]         | pal_hi[(w0 >> 8) & 0xFFu];
			d[1] = pal_lo[(w0 >> 16) & 0xFFu] | pal_hi[w0 >> 24];
			d[2] = pal_lo[w1 & 0xFFu]         | pal_hi[(w1 >> 8) & 0xFFu];
			d[3] = pal_lo[(w1 >> 16) & 0xFFu] | pal_hi[w1 >> 24];
			d += 4;
		}
	}
	else if (s_pal_dirty_count > 0u)
	{
		const uint8_t *pd = s_pal_dirty;
		while (quads--)
		{
			uint32_t w0 = s32[0];
			uint32_t w1 = s32[1];
			s32 += 2;
			if (w0 != prev[0] ||
			    pd[w0 & 0xFFu] || pd[(w0 >> 8) & 0xFFu] ||
			    pd[(w0 >> 16) & 0xFFu] || pd[w0 >> 24])
			{
				prev[0] = w0;
				d[0] = pal_lo[w0 & 0xFFu]         | pal_hi[(w0 >> 8) & 0xFFu];
				d[1] = pal_lo[(w0 >> 16) & 0xFFu] | pal_hi[w0 >> 24];
				wrote = true;
			}
			if (w1 != prev[1] ||
			    pd[w1 & 0xFFu] || pd[(w1 >> 8) & 0xFFu] ||
			    pd[(w1 >> 16) & 0xFFu] || pd[w1 >> 24])
			{
				prev[1] = w1;
				d[2] = pal_lo[w1 & 0xFFu]         | pal_hi[(w1 >> 8) & 0xFFu];
				d[3] = pal_lo[(w1 >> 16) & 0xFFu] | pal_hi[w1 >> 24];
				wrote = true;
			}
			prev += 2;
			d += 4;
		}
		memset(s_pal_dirty, 0, sizeof(s_pal_dirty));
		s_pal_dirty_count = 0u;
	}
	else
	{
		while (quads--)
		{
			uint32_t w0 = s32[0];
			uint32_t w1 = s32[1];
			s32 += 2;
			if (w0 != prev[0])
			{
				prev[0] = w0;
				d[0] = pal_lo[w0 & 0xFFu]         | pal_hi[(w0 >> 8) & 0xFFu];
				d[1] = pal_lo[(w0 >> 16) & 0xFFu] | pal_hi[w0 >> 24];
				wrote = true;
			}
			if (w1 != prev[1])
			{
				prev[1] = w1;
				d[2] = pal_lo[w1 & 0xFFu]         | pal_hi[(w1 >> 8) & 0xFFu];
				d[3] = pal_lo[(w1 >> 16) & 0xFFu] | pal_hi[w1 >> 24];
				wrote = true;
			}
			prev += 2;
			d += 4;
		}
	}

	if (draw_bottom_bar(fb))
		wrote = true;
	if (wrote)
		hs_cache_wb_drain();
}

uint32_t hs_video_vblanks(void)
{
	return s_vblanks;
}

void hs_video_wait_vblank(void)
{
	uint32_t start = s_vblanks;
	uint32_t spins = 2000000u;
	while (s_vblanks == start)
	{
		if (--spins == 0)
			return;
	}
}

void hs_video_present(void)
{
	/* Single persistent framebuffer (HS_FB0); hs_video_blit_vga() already drains
	 * the BIU write buffer once at end of blit. */
}
