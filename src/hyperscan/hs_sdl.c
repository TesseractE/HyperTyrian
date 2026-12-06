#include "SDL.h"

#include "hs_irq.h"
#include "hs_timer.h"
#include "hs_video.h"
#include "hs_input.h"
#include "hs_cd.h"
#include "hs_iso9660.h"
#include "hs_audio.h"
#include "hs_card.h"
#include "hs_usb.h"
#include "hs_ramcache.h"
#include "hs_rfid_xmen.h"
#include "hs_boot_art.h"
#include "hs_cpu_p2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool s_hw_inited = false;
static bool s_ingame = false;
static bool s_text_input = false;
static int  s_quicksave_req = 0;
static int  s_quickload_req = 0;

/* Event queue */
#define EV_Q_SIZE 64
static SDL_Event s_ev_q[EV_Q_SIZE];
static int s_ev_head = 0;
static int s_ev_tail = 0;
static int s_ev_count = 0;

/* Menu auto-repeat timing */
static uint8_t  s_prev_dpad = 0;
static uint32_t s_dpad_repeat_ms = 0;
static uint16_t s_prev_btns = 0;
static uint32_t s_last_poll_ms = 0;

/* Audio IRQ lock nesting */
static int      s_audio_lock_depth = 0;
static uint32_t s_audio_lock_state = 0;

/* Virtual joystick handles */
struct SDL_Joystick
{
	int pad_idx;
};
static struct SDL_Joystick s_joys[2] = { { 0 }, { 1 } };

/* Dummy window/renderer/texture handles */
static int s_dummy_win = 1;
static int s_dummy_ren = 1;
static int s_dummy_tex = 1;

static bool s_p2_lt_pending = false;
static bool s_p2_rt_pending = false;
static bool s_p2_chord_consumed = false;

bool hs_sdl_is_ingame(void)
{
	return s_ingame;
}

static bool s_in_pause_menu = false;
static bool s_suppress_start_btn = false;

void hs_sdl_set_pause_menu(int in_pause)
{
	if (s_in_pause_menu && !in_pause)
		s_suppress_start_btn = true;
	s_in_pause_menu = (in_pause != 0);
}

void hs_sdl_set_ingame(int ingame)
{
	bool next = (ingame != 0);
	if (next != s_ingame)
	{
		s_ingame = next;
		s_p2_lt_pending = false;
		s_p2_rt_pending = false;
		s_p2_chord_consumed = false;
		/* Flush stale events and sync pad state so holding START while opening
		 * the pause menu can never immediately dismiss or trigger it. */
		s_ev_head = 0;
		s_ev_tail = 0;
		s_ev_count = 0;
		const hs_pad_t *p = hs_input_pad(0);
		if (p && p->ok)
		{
			s_prev_btns = p->buttons;
			s_prev_dpad = p->dpad;
		}
	}
	hs_card_set_poll_interval(s_ingame ? 1500u : 250u);
}

int hs_sdl_consume_quicksave_hotkey(void)
{
	int v = s_quicksave_req;
	s_quicksave_req = 0;
	return v;
}

int hs_sdl_consume_quickload_hotkey(void)
{
	int v = s_quickload_req;
	s_quickload_req = 0;
	return v;
}

int hs_sdl_has_quicksave_hotkey(void)
{
	return (s_quicksave_req || s_quickload_req) ? 1 : 0;
}

static void push_key_ev(SDL_Scancode sc, int down)
{
	SDL_Event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = down ? SDL_KEYDOWN : SDL_KEYUP;
	ev.key.state = down ? SDL_PRESSED : SDL_RELEASED;
	ev.key.keysym.scancode = sc;
	SDL_PushEvent(&ev);
}

static void push_key_tap(SDL_Scancode sc)
{
	push_key_ev(sc, 1);
	push_key_ev(sc, 0);
}

static void push_text_str(const char *s)
{
	SDL_Event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = SDL_TEXTINPUT;
	SDL_strlcpy(ev.text.text, s, sizeof(ev.text.text));
	SDL_PushEvent(&ev);
}

static void hs_disable_watchdog(void)
{
	/* Disable SPG290 hardware watchdog (2DK Watchdog::Disable sequence) */
	*(volatile uint32_t *)0x88170008u = 0xA0000005u;
	*(volatile uint32_t *)0x88170000u &= ~0x80000000u;
	*(volatile uint32_t *)0x88170008u = 0xA0000005u;
}

static bool s_boot_bg_drawn = false;

static uint16_t darken_rgb565(uint16_t c)
{
	/* Darken pixel to ~35% brightness for translucent Tyrian panel shading */
	uint32_t r = (c >> 11) & 0x1Fu;
	uint32_t g = (c >> 5)  & 0x3Fu;
	uint32_t b =  c        & 0x1Fu;
	r = (r * 3u) >> 3;
	g = (g * 3u) >> 3;
	b = (b * 3u) >> 3;
	return (uint16_t)((r << 11) | (g << 5) | b);
}

static void draw_boot_backdrop(uint16_t *fb)
{
	/* Deep-space Tyrian menu aesthetic: dark space + iconic diagonal blue grid +
	 * warm crimson planet glow behind center + crisp starfield. */
	for (int y = 0; y < HS_VIDEO_H; y++)
	{
		uint16_t *row = fb + y * HS_VIDEO_W;
		int dy = y - 122;
		int dy2 = dy * dy;
		for (int x = 0; x < HS_VIDEO_W; x++)
		{
			/* Subtle deep navy vertical space tone */
			int r = 2, g = 4, b = 10;

			/* Iconic Tyrian diagonal blue vector grid (echoes TYRIAN.PIC #2) */
			int u = (x + y * 2) % 28;
			int v = (x - y * 2 + 1024) % 28;
			if (u == 0 || v == 0)
			{
				r += 5;
				g += 24;
				b += 54;
			}
			else if (u == 1 || v == 1)
			{
				r += 2;
				g += 10;
				b += 24;
			}

			/* Subtle Tyrian crimson planet sphere centered behind panel */
			int dx = x - 160;
			int d2 = dx * dx + dy2;
			if (d2 < 78 * 78)
			{
				int rim = (78 * 78 - d2) >> 6; /* 0..95 */
				int sheen = ((dx < 0 ? -dx : dx) < 55 && dy < 20) ? 14 : 0;
				int pr = 22 + (rim * 58) / 96 + sheen;
				int pg = 5  + (rim * 16) / 96 + (sheen >> 2);
				int pb = 4  + (rim * 8)  / 96;
				r = pr;
				g = pg;
				b = pb;
			}
			else if (d2 < 86 * 86)
			{
				/* Atmospheric halo */
				int halo = (86 * 86 - d2) >> 6;
				r += (halo * 22) / 22;
				g += (halo * 5)  / 22;
				b += (halo * 4)  / 22;
			}

			if (r > 255) r = 255;
			if (g > 255) g = 255;
			if (b > 255) b = 255;
			row[x] = hs_rgb565((uint8_t)r, (uint8_t)g, (uint8_t)b);
		}
	}

	/* Deterministic crisp starfield outside the planet disc */
	uint32_t rng = 0x54595232u;
	for (int i = 0; i < 65; i++)
	{
		rng = rng * 1664525u + 1013904223u;
		int sx = (int)((rng >> 16) % (HS_VIDEO_W - 8)) + 4;
		rng = rng * 1664525u + 1013904223u;
		int sy = (int)((rng >> 16) % (HS_VIDEO_H - 12)) + 6;
		int dx = sx - 160, dy = sy - 122;
		if (dx * dx + dy * dy < 82 * 82)
			continue;
		uint16_t scol = (i & 3) == 0 ? hs_rgb565(225, 235, 255)
		              : (i & 1) == 0 ? hs_rgb565(135, 165, 210)
		                             : hs_rgb565(75, 100, 145);
		fb[sy * HS_VIDEO_W + sx] = scol;
	}

	/* Draw authentic Tyrian 2000 FONT_LARGE 'HyperTyrian' logo with 2px drop shadow */
	const int lx = (HS_VIDEO_W - HS_BOOT_LOGO_W) / 2;
	const int ly = 42;
	for (int y = 0; y < HS_BOOT_LOGO_H; y++)
	{
		const uint8_t *srow = hs_boot_logo_4bpp + y * HS_BOOT_LOGO_STRIDE;
		for (int x = 0; x < HS_BOOT_LOGO_W; x++)
		{
			uint8_t b = srow[x >> 1];
			uint8_t v = (x & 1) ? (b >> 4) : (b & 0x0Fu);
			if (v != 0)
			{
				/* Drop shadow (+2,+2) */
				int sy = ly + y + 2;
				int sx = lx + x + 2;
				if (sy < HS_VIDEO_H && sx < HS_VIDEO_W)
					fb[sy * HS_VIDEO_W + sx] = darken_rgb565(fb[sy * HS_VIDEO_W + sx]);
			}
		}
	}
	for (int y = 0; y < HS_BOOT_LOGO_H; y++)
	{
		const uint8_t *srow = hs_boot_logo_4bpp + y * HS_BOOT_LOGO_STRIDE;
		for (int x = 0; x < HS_BOOT_LOGO_W; x++)
		{
			uint8_t b = srow[x >> 1];
			uint8_t v = (x & 1) ? (b >> 4) : (b & 0x0Fu);
			if (v != 0)
				fb[(ly + y) * HS_VIDEO_W + (lx + x)] = hs_boot_gold_pal[v];
		}
	}

	/* Shaded translucent bronze-bordered Tyrian panel (x=40..280, y=76..178) */
	const int px0 = 40, py0 = 76, px1 = 280, py1 = 178;
	for (int y = py0; y <= py1; y++)
	{
		uint16_t *row = fb + y * HS_VIDEO_W;
		for (int x = px0; x <= px1; x++)
			row[x] = hs_rgb565(8, 6, 8);
	}

	const uint16_t hi = hs_boot_gold_pal[11];
	const uint16_t mid = hs_boot_gold_pal[7];
	const uint16_t lo = hs_boot_gold_pal[3];
	for (int x = px0; x <= px1; x++)
	{
		fb[py0 * HS_VIDEO_W + x] = hi;
		fb[(py0 + 1) * HS_VIDEO_W + x] = mid;
		fb[(py1 - 1) * HS_VIDEO_W + x] = lo;
		fb[py1 * HS_VIDEO_W + x] = mid;
	}
	for (int y = py0; y <= py1; y++)
	{
		fb[y * HS_VIDEO_W + px0] = hi;
		fb[y * HS_VIDEO_W + px0 + 1] = mid;
		fb[y * HS_VIDEO_W + px1 - 1] = lo;
		fb[y * HS_VIDEO_W + px1] = mid;
	}
	/* Metallic corner rivets */
	const uint16_t rivet = hs_boot_gold_pal[14];
	fb[(py0 + 3) * HS_VIDEO_W + (px0 + 3)] = rivet;
	fb[(py0 + 3) * HS_VIDEO_W + (px1 - 3)] = rivet;
	fb[(py1 - 3) * HS_VIDEO_W + (px0 + 3)] = rivet;
	fb[(py1 - 3) * HS_VIDEO_W + (px1 - 3)] = rivet;
}

void hs_load_progress(const char *heading, int pct, const char *step, uint16_t step_color, int reset_bg)
{
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;

	uint16_t *fb = hs_video_backbuf();
	const uint16_t panel_bg = hs_rgb565(8, 6, 8);
	if (reset_bg)
	{
		hs_video_clear(0x0000u);
		draw_boot_backdrop(fb);
#ifdef HS_USB_ASSETS_TEST
		const char *ver = "v1.0  (USB TEST EDITION)";
#else
		const char *ver = "v1.0  HYPERSCAN EDITION";
#endif
		int vlen = (int)strlen(ver);
		hs_video_draw_text(fb, (HS_VIDEO_W - vlen * 6) / 2, 86, ver, hs_boot_gold_pal[9], panel_bg);

		const char *h = (heading && heading[0]) ? heading : "SYSTEM INITIALIZATION";
		int hlen = (int)strlen(h);
		int hx = (HS_VIDEO_W - hlen * 6) / 2;
		if (hx < 48)
			hx = 48;
		hs_video_draw_text(fb, hx, 100, h, hs_boot_gold_pal[13], panel_bg);
	}

	/* Tyrian metallic gold/amber HUD progress bar (200x14 centered at x=60, y=116) */
	const int bx = 60, by = 116, bw = 200, bh = 14;
	const uint16_t b_hi  = hs_boot_gold_pal[9];
	const uint16_t b_lo  = hs_boot_gold_pal[3];
	const uint16_t well  = hs_rgb565(12, 9, 10);
	const int inner_w = bw - 4;
	const int fill_w  = (inner_w * pct) / 100;

	for (int x = bx; x < bx + bw; x++)
	{
		fb[by * HS_VIDEO_W + x] = b_lo;
		fb[(by + bh - 1) * HS_VIDEO_W + x] = b_hi;
	}
	for (int y = by + 1; y < by + bh - 1; y++)
	{
		fb[y * HS_VIDEO_W + bx] = b_lo;
		fb[y * HS_VIDEO_W + bx + bw - 1] = b_hi;
		int row_i = y - (by + 2);
		uint16_t fcol = (row_i <= 1) ? hs_boot_gold_pal[14]
		              : (row_i <= 3) ? hs_boot_gold_pal[12]
		              : (row_i <= 6) ? hs_boot_gold_pal[9]
		                             : hs_boot_gold_pal[6];
		uint16_t notch = hs_boot_gold_pal[4];
		for (int x = bx + 1; x < bx + bw - 1; x++)
		{
			if (y >= by + 2 && y < by + bh - 2 && x >= bx + 2 && x < bx + 2 + fill_w)
			{
				int rx = x - (bx + 2);
				fb[y * HS_VIDEO_W + x] = ((rx > 0) && ((rx & 7) == 0)) ? notch : fcol;
			}
			else
			{
				fb[y * HS_VIDEO_W + x] = well;
			}
		}
	}

	/* Clear inside panel below progress bar (x=46..274, y=132..172) */
	for (int y = by + bh + 4; y <= 172; y++)
	{
		uint16_t *row = fb + y * HS_VIDEO_W;
		for (int x = 46; x <= 274; x++)
			row[x] = panel_bg;
	}

	char pct_buf[8];
	snprintf(pct_buf, sizeof(pct_buf), "%d%%", pct);
	int plen = (int)strlen(pct_buf);
	hs_video_draw_text(fb, (HS_VIDEO_W - plen * 6) / 2, by + bh + 8, pct_buf, hs_boot_gold_pal[14], panel_bg);

	if (step)
	{
		/* Warm Tyrian gold-cream for normal boot steps; preserve red/green accents */
		uint16_t col = step_color;
		if (col == hs_rgb565(180, 195, 215))
			col = hs_boot_gold_pal[11];
		int len = (int)strlen(step);
		int x = (HS_VIDEO_W - len * 6) / 2;
		if (x < 48)
			x = 48;
		hs_video_draw_text(fb, x, by + bh + 24, step, col, panel_bg);
	}
	hs_cache_wb_drain();
}

void hs_boot_progress(int pct, const char *step, uint16_t step_color)
{
	int reset = !s_boot_bg_drawn;
	s_boot_bg_drawn = true;
	hs_load_progress("SYSTEM INITIALIZATION", pct, step, step_color, reset);
}

int SDL_Init(Uint32 flags)
{
	(void)flags;
	if (!s_hw_inited)
	{
		s_hw_inited = true;
		hs_disable_watchdog();
		hs_irq_init();
		hs_video_init();

		hs_boot_progress(5, "INIT TIMER & INPUT...", hs_rgb565(180, 195, 215));
		hs_timer_init();
		hs_input_init();
		hs_input_sample_xmas_boot();

#ifdef HS_USB_ASSETS_TEST
		hs_boot_progress(20, "MOUNTING USB DRIVE...", hs_rgb565(180, 195, 215));
		hs_usb_init();
		if (!hs_usb_available())
			hs_boot_progress(20, "USB DRIVE NOT FOUND!", hs_rgb565(255, 90, 90));
		else
			printf("[HS] USB test mode mounted (bios=%d)\n", hs_irq_has_bios());
		hs_input_check_xmas_boot();
#else
		hs_boot_progress(15, "MOUNTING GAME DISC...", hs_rgb565(180, 195, 215));
		if (!hs_irq_has_bios())
			hs_cd_init();
		if (hs_iso_mount() != 0)
		{
			printf("[HS] WARNING: ISO9660 mount failed!\n");
			hs_boot_progress(15, "DISC MOUNT FAILED!", hs_rgb565(255, 90, 90));
		}
		else
		{
			printf("[HS] ISO9660 mounted (bios=%d)\n", hs_irq_has_bios());
		}

		hs_input_check_xmas_boot();
		hs_boot_progress(28, "CHECKING USB SAVE DRIVE...", hs_rgb565(180, 195, 215));
		hs_usb_init();
#endif

		hs_boot_progress(38, "INIT RFID READER...", hs_rgb565(180, 195, 215));
		hs_card_init();
		hs_rfid_init();
		hs_ramcache_init();
		hs_input_sample_xmas_boot();

		hs_boot_progress(46, "CACHING MUSIC & MENU ART...", hs_rgb565(180, 195, 215));
		hs_ramcache_preload_file("MUSIC.MUS");
		hs_ramcache_preload_file("TYRIAN.PIC");
		hs_ramcache_preload_file("TYRIAN.HDT");

		printf("[HS] Boot ready: bios=%d xmas=%d usb=%d\n",
		       hs_irq_has_bios(),
		       hs_input_xmas_boot_latched() ? 1 : 0,
		       hs_usb_available() ? 1 : 0);

		if (hs_usb_available())
			hs_video_toast("USB SAVE DRIVE READY", hs_rgb565(120, 255, 140), 2500);
		else
			hs_video_toast("NO USB - RAM QUICKSAVE MODE", hs_rgb565(255, 220, 120), 2500);
	}
	return 0;
}

int SDL_InitSubSystem(Uint32 flags)
{
	return SDL_Init(flags);
}

void SDL_QuitSubSystem(Uint32 flags)
{
	if (flags & SDL_INIT_AUDIO)
		hs_audio_shutdown();
}

void SDL_Quit(void)
{
	hs_audio_shutdown();
	hs_timer_shutdown();
}

const char *SDL_GetError(void)
{
	return "";
}

Uint32 SDL_GetTicks(void)
{
	return hs_timer_ms();
}

void SDL_Delay(Uint32 ms)
{
	hs_timer_delay_ms(ms);
}

char *SDL_GetBasePath(void)
{
	return NULL;
}

void SDL_free(void *mem)
{
	free(mem);
}

size_t SDL_strlcpy(char *dst, const char *src, size_t maxlen)
{
	size_t srclen = strlen(src);
	if (maxlen > 0)
	{
		size_t copy = (srclen >= maxlen) ? (maxlen - 1) : srclen;
		memcpy(dst, src, copy);
		dst[copy] = '\0';
	}
	return srclen;
}

SDL_bool SDL_SetHint(const char *name, const char *value)
{
	(void)name;
	(void)value;
	return SDL_TRUE;
}

/* Surfaces */
SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int width, int height, int depth,
                                  Uint32 Rmask, Uint32 Gmask, Uint32 Bmask, Uint32 Amask)
{
	(void)flags; (void)Rmask; (void)Gmask; (void)Bmask; (void)Amask;
	SDL_Surface *s = calloc(1, sizeof(SDL_Surface));
	if (!s)
		return NULL;
	s->format = calloc(1, sizeof(SDL_PixelFormat));
	if (!s->format)
	{
		free(s);
		return NULL;
	}
	s->format->BitsPerPixel  = (Uint8)depth;
	s->format->BytesPerPixel = (Uint8)((depth + 7) / 8);
	s->w = width;
	s->h = height;
	s->pitch = width * s->format->BytesPerPixel;
	s->pixels = calloc((size_t)height, (size_t)s->pitch);
	if (!s->pixels)
	{
		free(s->format);
		free(s);
		return NULL;
	}
	return s;
}

void SDL_FreeSurface(SDL_Surface *surface)
{
	if (!surface)
		return;
	free(surface->pixels);
	free(surface->format);
	free(surface);
}

int SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color)
{
	if (!dst || !dst->pixels)
		return -1;
	int x0 = rect ? rect->x : 0;
	int y0 = rect ? rect->y : 0;
	int w  = rect ? rect->w : dst->w;
	int h  = rect ? rect->h : dst->h;

	if (x0 < 0) { w += x0; x0 = 0; }
	if (y0 < 0) { h += y0; y0 = 0; }
	if (x0 + w > dst->w) w = dst->w - x0;
	if (y0 + h > dst->h) h = dst->h - y0;
	if (w <= 0 || h <= 0)
		return 0;

	Uint8 *p = (Uint8 *)dst->pixels + y0 * dst->pitch + x0;
	for (int y = 0; y < h; y++, p += dst->pitch)
		memset(p, (int)(color & 0xFFu), (size_t)w);
	return 0;
}

int SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect)
{
	if (!src || !dst || !src->pixels || !dst->pixels)
		return -1;

	int sx = srcrect ? srcrect->x : 0;
	int sy = srcrect ? srcrect->y : 0;
	int sw = srcrect ? srcrect->w : src->w;
	int sh = srcrect ? srcrect->h : src->h;
	int dx = dstrect ? dstrect->x : 0;
	int dy = dstrect ? dstrect->y : 0;

	if (sx < 0) { sw += sx; dx -= sx; sx = 0; }
	if (sy < 0) { sh += sy; dy -= sy; sy = 0; }
	if (dx < 0) { sw += dx; sx -= dx; dx = 0; }
	if (dy < 0) { sh += dy; sy -= dy; dy = 0; }
	if (sx + sw > src->w) sw = src->w - sx;
	if (sy + sh > src->h) sh = src->h - sy;
	if (dx + sw > dst->w) sw = dst->w - dx;
	if (dy + sh > dst->h) sh = dst->h - dy;
	if (sw <= 0 || sh <= 0)
		return 0;

	const Uint8 *sp = (const Uint8 *)src->pixels + sy * src->pitch + sx;
	Uint8       *dp = (Uint8 *)dst->pixels + dy * dst->pitch + dx;
	for (int y = 0; y < sh; y++, sp += src->pitch, dp += dst->pitch)
		memcpy(dp, sp, (size_t)sw);
	return 0;
}

SDL_PixelFormat *SDL_AllocFormat(Uint32 pixel_format)
{
	SDL_PixelFormat *f = calloc(1, sizeof(SDL_PixelFormat));
	if (!f)
		return NULL;
	f->format = pixel_format;
	if (pixel_format == SDL_PIXELFORMAT_RGB565)
	{
		f->BitsPerPixel  = 16;
		f->BytesPerPixel = 2;
	}
	else
	{
		f->BitsPerPixel  = 32;
		f->BytesPerPixel = 4;
	}
	return f;
}

void SDL_FreeFormat(SDL_PixelFormat *format)
{
	free(format);
}

Uint32 SDL_MapRGB(const SDL_PixelFormat *format, Uint8 r, Uint8 g, Uint8 b)
{
	if (format && format->format == SDL_PIXELFORMAT_RGB565)
		return (Uint32)hs_rgb565(r, g, b);
	return ((Uint32)r << 16) | ((Uint32)g << 8) | (Uint32)b;
}

const char *SDL_GetPixelFormatName(Uint32 format)
{
	return (format == SDL_PIXELFORMAT_RGB565) ? "RGB565" : "RGB888";
}

/* Video window/renderer stubs */
SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f)
{
	(void)t; (void)x; (void)y; (void)w; (void)h; (void)f;
	return (SDL_Window *)&s_dummy_win;
}
void SDL_DestroyWindow(SDL_Window *w) { (void)w; }
void SDL_ShowWindow(SDL_Window *w)
{
	(void)w;
	SDL_Event ev;
	memset(&ev, 0, sizeof(ev));
	ev.type = SDL_WINDOWEVENT;
	ev.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
	SDL_PushEvent(&ev);
}
int  SDL_GetNumVideoDisplays(void) { return 1; }
int  SDL_GetWindowDisplayIndex(SDL_Window *w) { (void)w; return 0; }
void SDL_GetWindowSize(SDL_Window *win, int *w, int *h) { (void)win; if (w) *w = 320; if (h) *h = 200; }
void SDL_SetWindowSize(SDL_Window *win, int w, int h) { (void)win; (void)w; (void)h; }
void SDL_SetWindowPosition(SDL_Window *win, int x, int y) { (void)win; (void)x; (void)y; }
int  SDL_GetDisplayBounds(int idx, SDL_Rect *r) { (void)idx; if (r) { r->x = 0; r->y = 0; r->w = 320; r->h = 200; } return 0; }
int  SDL_SetWindowFullscreen(SDL_Window *w, Uint32 f) { (void)w; (void)f; return 0; }

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int idx, Uint32 f) { (void)w; (void)idx; (void)f; return (SDL_Renderer *)&s_dummy_ren; }
void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
int  SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 R, Uint8 G, Uint8 B, Uint8 A) { (void)r; (void)R; (void)G; (void)B; (void)A; return 0; }
int  SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int  SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d) { (void)r; (void)t; (void)s; (void)d; return 0; }
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; hs_video_present(); }
int  SDL_RenderFlush(SDL_Renderer *r) { (void)r; return 0; }

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 fmt, int acc, int w, int h) { (void)r; (void)fmt; (void)acc; (void)w; (void)h; return (SDL_Texture *)&s_dummy_tex; }
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
int  SDL_QueryTexture(SDL_Texture *t, Uint32 *fmt, int *acc, int *w, int *h) { (void)t; if (fmt) *fmt = SDL_PIXELFORMAT_RGB565; if (acc) *acc = 1; if (w) *w = 320; if (h) *h = 200; return 0; }
int  SDL_LockTexture(SDL_Texture *t, const SDL_Rect *r, void **px, int *pitch) { (void)t; (void)r; if (px) *px = NULL; if (pitch) *pitch = 0; return -1; }
void SDL_UnlockTexture(SDL_Texture *t) { (void)t; }

/* Events + Hardware Polling (Controllers + X-Men RFID + Quicksave hotkeys) */
int SDL_PushEvent(SDL_Event *event)
{
	if (!event || s_ev_count >= EV_Q_SIZE)
		return 0;
	s_ev_q[s_ev_tail] = *event;
	s_ev_tail = (s_ev_tail + 1) % EV_Q_SIZE;
	s_ev_count++;
	return 1;
}

static void poll_hardware_inputs(void)
{
	uint32_t now = hs_timer_ms();
	if ((uint32_t)(now - s_last_poll_ms) < 5u)
		return;
	s_last_poll_ms = now;

	/* Poll RFID while BIOS gamepad scan is idle, BEFORE hs_input_poll() kicks off the next scan! */
	hs_rfid_poll();
	hs_input_poll();

	const hs_pad_t *p = hs_input_pad(0);
	if (!p->ok)
		return;

	uint16_t btns = p->buttons;
	uint16_t pressed = (uint16_t)(btns & ~s_prev_btns);
	s_prev_btns = btns;
	if (!(btns & HS_BTN_START))
		s_suppress_start_btn = false;

	/* Global RAM Quicksave / Quickload hotkeys: Select + LT / Select + RT */
	if (btns & HS_BTN_SELECT)
	{
		s_p2_lt_pending = false;
		s_p2_rt_pending = false;
		s_p2_chord_consumed = true;
		if (pressed & HS_BTN_LT)
		{
			s_quicksave_req = 1;
			return;
		}
		if (pressed & HS_BTN_RT)
		{
			s_quickload_req = 1;
			return;
		}
	}

	if (s_ingame)
	{
		/* P1 CPU-Wingman commands (only when SELECT is not held for Quicksave/Load):
		 *   LS + RS : Merge / Detach Steel Dragon (triggers immediately when both held)
		 *   LS      : Loose formation / Flank Fire (triggers on release if RS wasn't pressed)
		 *   RS      : Tight formation / Focus & Charge (triggers on release if LS wasn't pressed)
		 *   RED     : Switch P2 rear weapon firing mode (just like Single Player) */
		if (!(btns & HS_BTN_SELECT) && hs_cpu_p2_active())
		{
			if (pressed & HS_BTN_RED)
				hs_cpu_p2_toggle_weapon_mode();

			bool ls_now = (btns & HS_BTN_LS) != 0;
			bool rs_now = (btns & HS_BTN_RS) != 0;
			bool ls_edge = (pressed & HS_BTN_LS) != 0;
			bool rs_edge = (pressed & HS_BTN_RS) != 0;

			if (ls_now && rs_now)
			{
				if (!s_p2_chord_consumed)
				{
					hs_cpu_p2_toggle_merge();
					s_p2_chord_consumed = true;
				}
				s_p2_lt_pending = false;
				s_p2_rt_pending = false;
			}
			else
			{
				if (ls_edge && !s_p2_chord_consumed)
					s_p2_lt_pending = true;
				if (rs_edge && !s_p2_chord_consumed)
					s_p2_rt_pending = true;

				if (!ls_now && s_p2_lt_pending)
				{
					s_p2_lt_pending = false;
					if (!s_p2_chord_consumed)
						hs_cpu_p2_set_loose();
				}
				if (!rs_now && s_p2_rt_pending)
				{
					s_p2_rt_pending = false;
					if (!s_p2_chord_consumed)
						hs_cpu_p2_set_tight();
				}
				if (!ls_now && !rs_now)
					s_p2_chord_consumed = false;
			}
		}
		else if (!(btns & (HS_BTN_LS | HS_BTN_RS)))
		{
			s_p2_lt_pending = false;
			s_p2_rt_pending = false;
			s_p2_chord_consumed = false;
		}

		/* Note: START opens the in-game pause menu via joystick button 4
		 * (ingamemenu_pressed in mainint.c). Do NOT also push SDL_SCANCODE_ESCAPE
		 * here, or the duplicate ESC event immediately dismisses JE_inGameSetup()! */
		s_prev_dpad = p->dpad;
		return;
	}

	/* Menu navigation from Pad 1 */
	uint8_t dpad = p->dpad;
	uint8_t dpad_edge = (uint8_t)(dpad & ~s_prev_dpad);
	bool do_repeat = false;
	if (dpad != 0)
	{
		if (dpad != s_prev_dpad)
		{
			s_dpad_repeat_ms = now + 260u;
		}
		else if ((int32_t)(now - s_dpad_repeat_ms) >= 0)
		{
			do_repeat = true;
			s_dpad_repeat_ms = now + 110u;
		}
	}
	s_prev_dpad = dpad;

	uint8_t fire_dpad = do_repeat ? dpad : dpad_edge;
	if (fire_dpad & HS_DPAD_UP)    push_key_tap(SDL_SCANCODE_UP);
	if (fire_dpad & HS_DPAD_DOWN)  push_key_tap(SDL_SCANCODE_DOWN);
	if (fire_dpad & HS_DPAD_LEFT)  push_key_tap(SDL_SCANCODE_LEFT);
	if (fire_dpad & HS_DPAD_RIGHT) push_key_tap(SDL_SCANCODE_RIGHT);

	/* Text input helper: on HyperScan there is no keyboard. Pressing Green/Start
	 * confirms immediately; Yellow inserts "HYPERSCAN", Blue cancels, Red backspaces. */
	if (s_text_input)
	{
		if (pressed & HS_BTN_YELLOW)
			push_text_str("HYPERSCAN");
		if (pressed & HS_BTN_RED)
			push_key_tap(SDL_SCANCODE_BACKSPACE);
		if (pressed & (HS_BTN_GREEN | HS_BTN_START))
			push_key_tap(SDL_SCANCODE_RETURN);
		if (pressed & HS_BTN_BLUE)
			push_key_tap(SDL_SCANCODE_ESCAPE);
		return;
	}

	/* Standard menu buttons:
	 *   Green         -> Confirm (RETURN)
	 *   Start         -> Resume/Back (ESCAPE) in Pause Menu, Confirm (RETURN) in other menus
	 *   Blue          -> Cancel / Back (ESCAPE)
	 *   Red           -> Switch Rear Weapon Mode in weapon select menus (SLASH)
	 *   LT / RT       -> Left / Right (great for shop weapon upgrade power +/-)
	 */
	if (pressed & HS_BTN_GREEN)
		push_key_tap(SDL_SCANCODE_RETURN);
	if (pressed & HS_BTN_START)
		push_key_tap(s_in_pause_menu ? SDL_SCANCODE_ESCAPE : SDL_SCANCODE_RETURN);
	if (pressed & HS_BTN_BLUE)
		push_key_tap(SDL_SCANCODE_ESCAPE);
	if (pressed & HS_BTN_RED)
		push_key_tap(SDL_SCANCODE_SLASH);
	if (pressed & HS_BTN_LT)
		push_key_tap(SDL_SCANCODE_LEFT);
	if (pressed & HS_BTN_RT)
		push_key_tap(SDL_SCANCODE_RIGHT);
	if (pressed & HS_BTN_LS)
		push_key_tap(SDL_SCANCODE_PAGEUP);
	if (pressed & HS_BTN_RS)
		push_key_tap(SDL_SCANCODE_PAGEDOWN);
}

int SDL_PollEvent(SDL_Event *event)
{
	if (s_ev_count == 0)
		poll_hardware_inputs();

	if (s_ev_count == 0)
		return 0;

	if (event)
		*event = s_ev_q[s_ev_head];
	s_ev_head = (s_ev_head + 1) % EV_Q_SIZE;
	s_ev_count--;
	return 1;
}

void SDL_StartTextInput(void) { s_text_input = true; }
void SDL_StopTextInput(void)  { s_text_input = false; }

void hs_sdl_sync_buttons(void)
{
	s_ev_head = 0;
	s_ev_tail = 0;
	s_ev_count = 0;
	hs_input_poll();
	const hs_pad_t *p = hs_input_pad(0);
	if (p && p->ok)
	{
		s_prev_btns = p->buttons;
		s_prev_dpad = p->dpad;
	}
	s_last_poll_ms = hs_timer_ms();
}
int  SDL_ShowCursor(int toggle) { (void)toggle; return 0; }
int  SDL_SetRelativeMouseMode(SDL_bool enabled)
{
	hs_sdl_set_ingame(enabled ? 1 : 0);
	return 0;
}

SDL_Scancode SDL_GetScancodeFromName(const char *name)
{
	(void)name;
	return SDL_SCANCODE_UNKNOWN;
}

const char *SDL_GetScancodeName(SDL_Scancode scancode)
{
	(void)scancode;
	return "";
}

/* Joysticks (Pad 1 & Pad 2) */
int SDL_NumJoysticks(void) { return 2; }

SDL_Joystick *SDL_JoystickOpen(int device_index)
{
	if (device_index < 0 || device_index > 1)
		return NULL;
	return &s_joys[device_index];
}

void SDL_JoystickClose(SDL_Joystick *joystick) { (void)joystick; }

const char *SDL_JoystickName(SDL_Joystick *joystick)
{
	if (!joystick)
		return "HyperScan Pad";
	return (joystick->pad_idx == 0) ? "HyperScan Pad 1" : "HyperScan Pad 2";
}

int SDL_JoystickNumAxes(SDL_Joystick *j)    { (void)j; return 2; }
int SDL_JoystickNumButtons(SDL_Joystick *j) { (void)j; return 10; }
int SDL_JoystickNumHats(SDL_Joystick *j)    { (void)j; return 0; }

void SDL_JoystickUpdate(void)
{
	poll_hardware_inputs();
}

int SDL_JoystickEventState(int state) { (void)state; return SDL_IGNORE; }

Sint16 SDL_JoystickGetAxis(SDL_Joystick *joystick, int axis)
{
	if (!joystick)
		return 0;
	const hs_pad_t *p = hs_input_pad(joystick->pad_idx);
	if (!p->ok)
		return 0;
	int val = (axis == 0) ? (int)p->ax : (int)p->ay;
	int scaled = val * 256;
	if (scaled > 32767)  scaled = 32767;
	if (scaled < -32768) scaled = -32768;
	return (Sint16)scaled;
}

Uint8 SDL_JoystickGetButton(SDL_Joystick *joystick, int button)
{
	if (!joystick)
		return 0;
	const hs_pad_t *p = hs_input_pad(joystick->pad_idx);
	if (!p->ok)
		return 0;

	/* Ignore LT/RT as sidekick fire buttons while Select is held (quicksave/quickload combo) */
	uint16_t b = p->buttons;
	bool triggers_ok = !(b & HS_BTN_SELECT);
	switch (button)
	{
	case 0: return (b & HS_BTN_GREEN) ? 1 : 0; /* Fire */
	case 1: return (b & HS_BTN_RED)   ? 1 : 0; /* Change Rear Mode */
	case 2: return ((b & HS_BTN_YELLOW) || (triggers_ok && (b & HS_BTN_LT))) ? 1 : 0; /* Left Sidekick */
	case 3: return ((b & HS_BTN_BLUE)   || (triggers_ok && (b & HS_BTN_RT))) ? 1 : 0; /* Right Sidekick */
	case 4: return (!s_suppress_start_btn && (b & HS_BTN_START)) ? 1 : 0; /* Pause / Menu */
	case 5: return (b & HS_BTN_SELECT) ? 1 : 0; /* Select */
	case 6: return (b & HS_BTN_LS)     ? 1 : 0; /* Left Shoulder */
	case 7: return (b & HS_BTN_RS)     ? 1 : 0; /* Right Shoulder */
	case 8: return (triggers_ok && (b & HS_BTN_LT)) ? 1 : 0;
	case 9: return (triggers_ok && (b & HS_BTN_RT)) ? 1 : 0;
	default: return 0;
	}
}

Uint8 SDL_JoystickGetHat(SDL_Joystick *j, int hat)
{
	(void)j; (void)hat;
	return SDL_HAT_CENTERED;
}

/* Audio */
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int iscapture,
                                      const SDL_AudioSpec *desired, SDL_AudioSpec *obtained,
                                      int allowed_changes)
{
	(void)device; (void)iscapture; (void)allowed_changes;
	if (!desired || !desired->callback)
		return 0;

	uint32_t rate = hs_audio_init((uint32_t)desired->freq, desired->callback, desired->userdata);
	if (rate == 0)
		return 0;

	if (obtained)
	{
		*obtained = *desired;
		obtained->freq = (int)rate;
		obtained->format = AUDIO_S16SYS;
		obtained->channels = 1;
		obtained->samples = 1024;
	}
	return 1u;
}

void SDL_CloseAudioDevice(SDL_AudioDeviceID dev)
{
	(void)dev;
	hs_audio_shutdown();
}

void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on)
{
	(void)dev;
	hs_audio_pause(pause_on);
}

void SDL_LockAudioDevice(SDL_AudioDeviceID dev)
{
	(void)dev;
	if (s_audio_lock_depth == 0)
		s_audio_lock_state = hs_audio_lock();
	s_audio_lock_depth++;
}

void SDL_UnlockAudioDevice(SDL_AudioDeviceID dev)
{
	(void)dev;
	if (s_audio_lock_depth > 0)
	{
		s_audio_lock_depth--;
		if (s_audio_lock_depth == 0)
			hs_audio_unlock(s_audio_lock_state);
	}
}

int SDL_BuildAudioCVT(SDL_AudioCVT *cvt, SDL_AudioFormat src_format, Uint8 src_channels, int src_rate,
                      SDL_AudioFormat dst_format, Uint8 dst_channels, int dst_rate)
{
	(void)src_channels; (void)dst_channels;
	if (!cvt)
		return -1;
	memset(cvt, 0, sizeof(*cvt));
	cvt->needed = 1;
	cvt->src_format = src_format;
	cvt->dst_format = dst_format;
	cvt->src_rate = src_rate;
	cvt->dst_rate = dst_rate;
	/* S8 -> S16 doubles length (plus headroom if rate differs slightly). */
	cvt->len_mult = 2;
	if (dst_rate > src_rate && src_rate > 0)
		cvt->len_mult = 2 * ((dst_rate + src_rate - 1) / src_rate);
	return 1;
}

int SDL_ConvertAudio(SDL_AudioCVT *cvt)
{
	if (!cvt || !cvt->buf || cvt->len <= 0)
	{
		if (cvt)
			cvt->len_cvt = 0;
		return 0;
	}

	/* Convert AUDIO_S8 in-place (backwards!) to AUDIO_S16SYS.
	 * At 11025 -> 11029 Hz (< 0.04% pitch diff), 1:1 sample expansion is exact and instant! */
	if (cvt->src_format == AUDIO_S8 && cvt->dst_format == AUDIO_S16SYS)
	{
		const Sint8 *src = (const Sint8 *)cvt->buf;
		Sint16 *dst = (Sint16 *)cvt->buf;
		for (int i = cvt->len - 1; i >= 0; i--)
			dst[i] = (Sint16)((int)src[i] << 8);
		cvt->len_cvt = cvt->len * 2;
		return 0;
	}

	cvt->len_cvt = cvt->len;
	return 0;
}

/* Logging */
static void hs_log_default(void *userdata, int category, SDL_LogPriority priority, const char *message)
{
	(void)userdata; (void)category; (void)priority;
	if (message)
		printf("%s\n", message);
}

void SDL_LogSetPriority(int category, SDL_LogPriority priority)
{
	(void)category; (void)priority;
}

void SDL_LogGetOutputFunction(SDL_LogOutputFunction *callback, void **userdata)
{
	if (callback)
		*callback = hs_log_default;
	if (userdata)
		*userdata = NULL;
}

static void vlog_msg(const char *prefix, const char *fmt, va_list ap)
{
	if (prefix)
		fputs(prefix, stdout);
	vprintf(fmt, ap);
	putchar('\n');
}

void SDL_Log(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vlog_msg(NULL, fmt, ap);
	va_end(ap);
}

void SDL_LogDebug(int category, const char *fmt, ...)
{
	(void)category;
	va_list ap;
	va_start(ap, fmt);
	vlog_msg("[DBG] ", fmt, ap);
	va_end(ap);
}

void SDL_LogWarn(int category, const char *fmt, ...)
{
	(void)category;
	va_list ap;
	va_start(ap, fmt);
	vlog_msg("[WRN] ", fmt, ap);
	va_end(ap);
}

void SDL_LogError(int category, const char *fmt, ...)
{
	(void)category;
	va_list ap;
	va_start(ap, fmt);
	vlog_msg("[ERR] ", fmt, ap);
	va_end(ap);
}

int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *message, SDL_Window *window)
{
	(void)flags; (void)window;
	printf("[MSG] %s: %s\n", title ? title : "", message ? message : "");
	return 0;
}

/* Lightweight scaler stub (HyperScan outputs 320x200 directly to 320x240 QVGA TVE) */
#include "video_scale.h"
static void hs_noop_scaler(SDL_Surface *src, SDL_Texture *dst) { (void)src; (void)dst; }
uint scaler = 0;
const struct Scalers scalers[] = {
	{ 320, 200, hs_noop_scaler, hs_noop_scaler, "None" },
};
const uint scalers_count = 1;
void set_scaler_by_name(const char *name) { (void)name; scaler = 0; }
