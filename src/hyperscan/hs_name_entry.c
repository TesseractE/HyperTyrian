#include "hs_name_entry.h"

#include "hs_input.h"
#include "hs_timer.h"
#include "hs_video.h"

#include "config.h"
#include "fonthand.h"
#include "lds_play.h"
#include "loudness.h"
#include "nortsong.h"
#include "palette.h"
#include "picload.h"
#include "sndmast.h"
#include "sprite.h"
#include "vga256d.h"
#include "video.h"

#include <stdlib.h>
#include <string.h>

/* Vertical tumbler character wheel:
 * Index 0 is SPACE so empty slots stay cleanly blank if START is pressed immediately,
 * and a single DOWN tap lands directly on 'A'. */
static const char k_charset[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-!.?+";
#define CHARSET_LEN ((int)(sizeof(k_charset) - 1))

/* LT / RT quick-jump group stops: SPACE, A, N, 0, - */
static const int k_group_stops[] = { 0, 1, 14, 27, 37 };
#define GROUP_STOP_COUNT ((int)(sizeof(k_group_stops) / sizeof(k_group_stops[0])))

#define MAX_SLOTS 16

static int char_to_index(char ch)
{
	if (ch >= 'a' && ch <= 'z')
		ch = (char)(ch - 'a' + 'A');
	for (int i = 0; i < CHARSET_LEN; i++)
	{
		if (k_charset[i] == ch)
			return i;
	}
	return 0;
}

static int jump_group(int idx, int dir)
{
	if (dir > 0)
	{
		for (int i = 0; i < GROUP_STOP_COUNT; i++)
		{
			if (k_group_stops[i] > idx)
				return k_group_stops[i];
		}
		return k_group_stops[0];
	}
	else
	{
		for (int i = GROUP_STOP_COUNT - 1; i >= 0; i--)
		{
			if (k_group_stops[i] < idx)
				return k_group_stops[i];
		}
		return k_group_stops[GROUP_STOP_COUNT - 1];
	}
}

static void draw_hline(SDL_Surface *s, int x1, int x2, int y, Uint8 c)
{
	if (y < 0 || y >= s->h)
		return;
	if (x1 < 0) x1 = 0;
	if (x2 >= s->w) x2 = s->w - 1;
	if (x1 > x2) return;
	memset((Uint8 *)s->pixels + y * s->pitch + x1, c, (size_t)(x2 - x1 + 1));
}

static void draw_vline(SDL_Surface *s, int x, int y1, int y2, Uint8 c)
{
	if (x < 0 || x >= s->w)
		return;
	if (y1 < 0) y1 = 0;
	if (y2 >= s->h) y2 = s->h - 1;
	for (int y = y1; y <= y2; y++)
		((Uint8 *)s->pixels)[y * s->pitch + x] = c;
}

static void draw_bevel_box(SDL_Surface *s, int x1, int y1, int x2, int y2,
                           Uint8 fill, Uint8 hi, Uint8 lo, bool rivets)
{
	fill_rectangle_xy(s, x1, y1, x2, y2, fill);
	draw_hline(s, x1, x2, y1, hi);
	draw_vline(s, x1, y1, y2, hi);
	draw_hline(s, x1, x2, y2, lo);
	draw_vline(s, x2, y1, y2, lo);

	if (rivets)
	{
		Uint8 rhi = (Uint8)(11 * 16 + 11);
		Uint8 rlo = (Uint8)(11 * 16 + 1);
		int rx[4] = { x1 + 3, x2 - 4, x1 + 3, x2 - 4 };
		int ry[4] = { y1 + 3, y1 + 3, y2 - 4, y2 - 4 };
		for (int i = 0; i < 4; i++)
		{
			JE_pix(s, rx[i],     ry[i],     rhi);
			JE_pix(s, rx[i] + 1, ry[i],     rhi);
			JE_pix(s, rx[i],     ry[i] + 1, rhi);
			JE_pix(s, rx[i] + 1, ry[i] + 1, rlo);
		}
	}
}

static void draw_arrow_up(SDL_Surface *s, int cx, int top_y, Uint8 c)
{
	JE_pix(s, cx, top_y, c);
	draw_hline(s, cx - 1, cx + 1, top_y + 1, c);
	draw_hline(s, cx - 2, cx + 2, top_y + 2, c);
}

static void draw_arrow_down(SDL_Surface *s, int cx, int top_y, Uint8 c)
{
	draw_hline(s, cx - 2, cx + 2, top_y, c);
	draw_hline(s, cx - 1, cx + 1, top_y + 1, c);
	JE_pix(s, cx, top_y + 2, c);
}

/* Draw a single centered glyph from Tyrian's sprite fonts inside (cx, cy). */
static void draw_centered_glyph(SDL_Surface *s, int cx, int cy, char ch,
                                unsigned int font, unsigned int bank, int bright,
                                bool shadow)
{
	if (ch == ' ')
		return;

	int sid = fontMap[(unsigned char)ch];
	if (sid < 0 || !sprite_exists(font, sid))
		return;

	const Sprite *sp = sprite(font, sid);
	int gx = cx - (int)(sp->width / 2);
	int gy = cy - (int)(sp->height / 2);

	if (shadow)
		blit_sprite_dark(s, gx + 1, gy + 1, font, sid, false);
	blit_sprite_hv(s, gx, gy, font, sid, bank, bright);
}

/* Compute repeat interval (ms) with both analog deflection sensitivity and hold acceleration. */
static uint32_t calc_vert_repeat_ms(int abs_ay, uint32_t hold_ms)
{
	/* Gentle tilt (< 75) stays slow and controllable so you never overshoot your target letter.
	 * Full tilt (>= 75) smoothly accelerates across the alphabet the longer it is held. */
	if (abs_ay < 75)
	{
		if (hold_ms >= 700u) return 95u;
		if (hold_ms >= 350u) return 125u;
		return 165u;
	}
	else if (abs_ay < 105)
	{
		if (hold_ms >= 800u) return 68u;
		if (hold_ms >= 400u) return 95u;
		return 135u;
	}
	else
	{
		if (hold_ms >= 900u) return 48u;
		if (hold_ms >= 500u) return 65u;
		if (hold_ms >= 220u) return 95u;
		return 125u;
	}
}

static void render_tumbler(const hs_name_entry_opts_t *opts,
                           const uint8_t *bg_snap,
                           const int *slots,
                           int num_slots,
                           int cursor,
                           int vdir,
                           uint32_t frame_tick)
{
	if (bg_snap)
		memcpy(VGAScreen->pixels, bg_snap, (size_t)VGAScreen->pitch * (size_t)VGAScreen->h);

	/* Dialog panel bounds: 272 x 141 centered on 320x200 */
	const int bx1 = 24, by1 = 44, bx2 = 295, by2 = 184;

	/* Drop shadow */
	JE_barShade(VGAScreen, bx1 + 4, by1 + 4, bx2 + 4, by2 + 4);

	/* Outer bronze beveled frame + inner bevel */
	draw_bevel_box(VGAScreen, bx1, by1, bx2, by2,
	               (Uint8)(11 * 16 + 2), (Uint8)(11 * 16 + 9), (Uint8)(11 * 16 + 0), true);
	draw_hline(VGAScreen, bx1 + 1, bx2 - 1, by1 + 1, (Uint8)(11 * 16 + 5));
	draw_vline(VGAScreen, bx1 + 1, by1 + 1, by2 - 1, (Uint8)(11 * 16 + 5));
	draw_hline(VGAScreen, bx1 + 1, bx2 - 1, by2 - 1, (Uint8)(11 * 16 + 1));
	draw_vline(VGAScreen, bx2 - 1, by1 + 1, by2 - 1, (Uint8)(11 * 16 + 1));

	/* Header row: prompt on left, score/level on right */
	if (opts->prompt && opts->prompt[0] != '\0')
		JE_textShade(VGAScreen, bx1 + 10, by1 + 7, opts->prompt, 11, 5, DARKEN);

	if (opts->right_info && opts->right_info[0] != '\0')
	{
		int rw = JE_textWidth(opts->right_info, TINY_FONT);
		int rx = bx2 - 10 - rw;
		if (rx < bx1 + 140) rx = bx1 + 140;
		JE_textShade(VGAScreen, rx, by1 + 7, opts->right_info,
		             opts->is_highscore ? 12 : 8, 4, DARKEN);
	}

	/* Dark recessed well for character slots */
	const int wx1 = 34, wy1 = 65, wx2 = 285, wy2 = 133;
	fill_rectangle_xy(VGAScreen, wx1, wy1, wx2, wy2, (Uint8)(11 * 16 + 0));
	draw_hline(VGAScreen, wx1, wx2, wy1, (Uint8)(11 * 16 + 1));
	draw_vline(VGAScreen, wx1, wy1, wy2, (Uint8)(11 * 16 + 1));
	draw_hline(VGAScreen, wx1, wx2, wy2, (Uint8)(11 * 16 + 7));
	draw_vline(VGAScreen, wx2, wy1, wy2, (Uint8)(11 * 16 + 7));

	/* Slot geometry */
	const int pitch = (num_slots > 14) ? 15 : 16;
	const int total_w = num_slots * pitch;
	const int start_x = wx1 + ((wx2 - wx1 + 1) - total_w) / 2;
	const int center_y = 99;

	/* Subtle pulsing highlight for active center window */
	bool pulse = ((frame_tick / 12u) & 1u) != 0;
	Uint8 active_border = pulse ? (Uint8)(15 * 16 + 14) : (Uint8)(11 * 16 + 13);

	/* Draw non-active slots first so the tall active tumbler cleanly frames over neighbors */
	for (int i = 0; i < num_slots; i++)
	{
		if (i == cursor)
			continue;

		int cx = start_x + i * pitch + pitch / 2;
		char ch = k_charset[slots[i]];

		if (ch != ' ')
			draw_centered_glyph(VGAScreen, cx, center_y, ch, TINY_FONT, 15, 3, true);

		/* Slot underline */
		Uint8 ucol = (ch != ' ') ? (Uint8)(11 * 16 + 7) : (Uint8)(11 * 16 + 3);
		draw_hline(VGAScreen, cx - 5, cx + 5, center_y + 8, ucol);
	}

	/* Draw active vertical tumbler column */
	{
		int cx = start_x + cursor * pitch + pitch / 2;
		int tx1 = cx - 8;
		int tx2 = cx + 8;
		int ty1 = wy1 + 3;  /* 68 */
		int ty2 = wy2 - 3;  /* 130 */

		/* Tumbler dark shaft + gold frame */
		fill_rectangle_xy(VGAScreen, tx1, ty1, tx2, ty2, 0);
		JE_rectangle(VGAScreen, tx1, ty1, tx2, ty2, (Uint8)(11 * 16 + 12));

		/* Up / down directional indicators (flash bright white when actively rolling) */
		Uint8 up_col = (vdir < 0) ? (Uint8)(15 * 16 + 15) : (Uint8)(11 * 16 + 11);
		Uint8 dn_col = (vdir > 0) ? (Uint8)(15 * 16 + 15) : (Uint8)(11 * 16 + 11);
		draw_arrow_up(VGAScreen, cx, ty1 + 2, up_col);
		draw_arrow_down(VGAScreen, cx, ty2 - 4, dn_col);

		/* Neighboring characters above (prev) and below (next) */
		int cur_idx  = slots[cursor];
		int prev_idx = (cur_idx + CHARSET_LEN - 1) % CHARSET_LEN;
		int next_idx = (cur_idx + 1) % CHARSET_LEN;

		char prev_ch = k_charset[prev_idx];
		char cur_ch  = k_charset[cur_idx];
		char next_ch = k_charset[next_idx];

		if (prev_ch == ' ')
			draw_hline(VGAScreen, cx - 3, cx + 3, ty1 + 12, (Uint8)(11 * 16 + 6));
		else
			draw_centered_glyph(VGAScreen, cx, ty1 + 11, prev_ch, TINY_FONT, 11, -1, false);

		if (next_ch == ' ')
			draw_hline(VGAScreen, cx - 3, cx + 3, ty2 - 11, (Uint8)(11 * 16 + 6));
		else
			draw_centered_glyph(VGAScreen, cx, ty2 - 11, next_ch, TINY_FONT, 11, -1, false);

		/* Illuminated center selection box */
		int cy1 = center_y - 11; /* 88 */
		int cy2 = center_y + 11; /* 110 */
		fill_rectangle_xy(VGAScreen, tx1 + 1, cy1, tx2 - 1, cy2, (Uint8)(11 * 16 + 4));
		JE_rectangle(VGAScreen, tx1 + 1, cy1, tx2 - 1, cy2, active_border);

		if (cur_ch == ' ')
		{
			/* Crisp pulsing underscore indicator for SPACE */
			Uint8 sp_col = pulse ? (Uint8)(15 * 16 + 14) : (Uint8)(11 * 16 + 11);
			draw_hline(VGAScreen, cx - 4, cx + 4, center_y + 4, sp_col);
			draw_hline(VGAScreen, cx - 4, cx + 4, center_y + 5, sp_col);
		}
		else
		{
			/* Large bold active letter in SMALL_FONT_SHAPES (falls back to TINY_FONT if missing) */
			int sid = fontMap[(unsigned char)cur_ch];
			unsigned int fnt = (sid >= 0 && sprite_exists(SMALL_FONT_SHAPES, sid))
			                   ? SMALL_FONT_SHAPES : TINY_FONT;
			draw_centered_glyph(VGAScreen, cx, center_y, cur_ch, fnt, 15, 3, true);
		}
	}

	/* Trigger jump hint line */
	static const char k_hint[] = "LT/RT: JUMP A-Z / 0-9 / SPACE";
	int hw = JE_textWidth(k_hint, TINY_FONT);
	JE_textShade(VGAScreen, 160 - hw / 2, 138, k_hint, 8, 3, DARKEN);

	/* Bottom action buttons: OK / START and CANCEL / BLU */
	const int b_y1 = 152, b_y2 = 175;
	draw_bevel_box(VGAScreen, 46, b_y1, 150, b_y2,
	               (Uint8)(11 * 16 + 3), (Uint8)(11 * 16 + 13), (Uint8)(11 * 16 + 0), true);
	{
		static const char k_ok[] = "OK / START";
		int w = JE_textWidth(k_ok, TINY_FONT);
		JE_textShade(VGAScreen, 98 - w / 2, b_y1 + 9, k_ok, 15, 4, DARKEN);
	}

	draw_bevel_box(VGAScreen, 170, b_y1, 274, b_y2,
	               (Uint8)(11 * 16 + 2), (Uint8)(11 * 16 + 7), (Uint8)(11 * 16 + 0), true);
	{
		static const char k_can[] = "CANCEL / BLU";
		int w = JE_textWidth(k_can, TINY_FONT);
		JE_textShade(VGAScreen, 222 - w / 2, b_y1 + 9, k_can, 11, 2, DARKEN);
	}
}

bool hs_name_entry(const hs_name_entry_opts_t *opts, char *out_buf, size_t out_size)
{
	if (!opts || !out_buf || out_size == 0)
		return false;

	int num_slots = (int)opts->max_len;
	if (num_slots < 1) num_slots = 1;
	if (num_slots > MAX_SLOTS) num_slots = MAX_SLOTS;
	if ((size_t)num_slots >= out_size) num_slots = (int)(out_size - 1);

	int slots[MAX_SLOTS];
	for (int i = 0; i < MAX_SLOTS; i++)
		slots[i] = 0;

	/* Prefill initial text (if provided) and trim trailing spaces */
	int init_len = 0;
	if (opts->initial_text && opts->initial_text[0] != '\0')
	{
		int raw_len = (int)strlen(opts->initial_text);
		if (raw_len > num_slots) raw_len = num_slots;
		while (raw_len > 0 && opts->initial_text[raw_len - 1] == ' ')
			raw_len--;
		for (int i = 0; i < raw_len; i++)
			slots[i] = char_to_index(opts->initial_text[i]);
		init_len = raw_len;
	}

	/* Place cursor right after prefilled text (or at last slot if full), so pressing START
	 * immediately confirms the remembered/blank name without altering any letter. */
	int cursor = (init_len < num_slots) ? init_len : (num_slots - 1);

	/* Prepare clean backdrop snapshot */
	size_t snap_bytes = (size_t)VGAScreen->pitch * (size_t)VGAScreen->h;
	uint8_t *bg_snap = (uint8_t *)malloc(snap_bytes);
	uint8_t *orig_snap = NULL;

	if (opts->is_highscore)
	{
		JE_loadPic(VGAScreen, timedBattleMode ? 13 : 2, false);
		if (opts->title && opts->title[0] != '\0')
			JE_dString(VGAScreen, JE_fontCenter(opts->title, FONT_SHAPES), 3, opts->title, FONT_SHAPES);
		if (opts->subtitle && opts->subtitle[0] != '\0')
			JE_dString(VGAScreen, JE_fontCenter(opts->subtitle, SMALL_FONT_SHAPES), 26, opts->subtitle, SMALL_FONT_SHAPES);
	}
	else
	{
		orig_snap = (uint8_t *)malloc(snap_bytes);
		if (orig_snap)
			memcpy(orig_snap, VGAScreen->pixels, snap_bytes);
		/* Subtle dark-glass modal dimming over the Save Game screen */
		JE_barShade(VGAScreen, 0, 0, 319, 199);
	}

	if (bg_snap)
		memcpy(bg_snap, VGAScreen->pixels, snap_bytes);

	/* Set bottom hardware status bar legend */
	hs_video_set_status("UP/DN:CHAR  GRN:NEXT  RED:DEL  START:OK", hs_rgb565(220, 236, 252));

	/* First render + optional smooth fade-in */
	render_tumbler(opts, bg_snap, slots, num_slots, cursor, 0, 0);
	JE_showVGA();
	if (opts->fade_in)
		fade_palette(colors, 15, 0, 255);

	/* Debounce: capture currently-held buttons from the menu click that opened this dialog */
	hs_input_poll();
	uint16_t prev_btns = hs_input_pad(0)->ok ? hs_input_pad(0)->buttons : 0u;

	int prev_vdir = 0;
	uint32_t vdir_start_ms = 0;
	uint32_t vdir_next_ms = 0;

	int prev_hdir = 0;
	uint32_t hdir_next_ms = 0;

	uint32_t frame_tick = 0;
	bool done = false;
	bool confirmed = false;

	while (!done)
	{
		setFrameCount(1);

		hs_input_poll();
		const hs_pad_t *p = hs_input_pad(0);
		uint32_t now = hs_timer_ms();

		int vdir = 0;
		int hdir = 0;

		if (p->ok)
		{
			uint16_t btns = p->buttons;
			uint16_t pressed = (uint16_t)(btns & ~prev_btns);
			prev_btns = btns;

			int ax = (int)p->ax;
			int ay = (int)p->ay;
			int abs_ax = (ax < 0) ? -ax : ax;
			int abs_ay = (ay < 0) ? -ay : ay;

			/* Dominant-axis lock prevents accidental left/right slot jumps while rolling letters */
			if (abs_ay >= 38 && abs_ay >= abs_ax)
				vdir = (ay < 0) ? -1 : 1;
			else if (abs_ax >= 52 && abs_ax > abs_ay)
				hdir = (ax < 0) ? -1 : 1;

			/* Vertical letter rolling with analog deflection + hold-time acceleration */
			if (vdir != 0)
			{
				bool step = false;
				if (vdir != prev_vdir)
				{
					step = true;
					vdir_start_ms = now;
					vdir_next_ms = now + 220u;
				}
				else if ((int32_t)(now - vdir_next_ms) >= 0)
				{
					step = true;
					uint32_t hold_ms = (uint32_t)(now - vdir_start_ms);
					vdir_next_ms = now + calc_vert_repeat_ms(abs_ay, hold_ms);
				}

				if (step)
				{
					/* DOWN (+1) advances A->B->C (toward letter shown below);
					 * UP (-1) reverses C->B->A (toward letter shown above). */
					slots[cursor] = (slots[cursor] + vdir + CHARSET_LEN) % CHARSET_LEN;
					JE_playSampleNum(S_CURSOR);
				}
			}
			prev_vdir = vdir;

			/* Horizontal slot navigation */
			if (hdir != 0)
			{
				bool step = false;
				if (hdir != prev_hdir)
				{
					step = true;
					hdir_next_ms = now + 240u;
				}
				else if ((int32_t)(now - hdir_next_ms) >= 0)
				{
					step = true;
					hdir_next_ms = now + 130u;
				}

				if (step)
				{
					int next_c = cursor + hdir;
					if (next_c >= 0 && next_c < num_slots)
					{
						cursor = next_c;
						JE_playSampleNum(S_CLICK);
					}
				}
			}
			prev_hdir = hdir;

			/* LT / RT: Jump character groups (SPACE / A / N / 0 / -) */
			if (pressed & HS_BTN_RT)
			{
				slots[cursor] = jump_group(slots[cursor], +1);
				JE_playSampleNum(S_CURSOR);
			}
			if (pressed & HS_BTN_LT)
			{
				slots[cursor] = jump_group(slots[cursor], -1);
				JE_playSampleNum(S_CURSOR);
			}

			/* YELLOW: Insert SPACE and advance cursor */
			if (pressed & HS_BTN_YELLOW)
			{
				slots[cursor] = 0;
				if (cursor < num_slots - 1)
					cursor++;
				JE_playSampleNum(S_CLICK);
			}

			/* GREEN: Lock current slot and advance cursor (or confirm if on final slot) */
			if (pressed & HS_BTN_GREEN)
			{
				if (cursor < num_slots - 1)
				{
					cursor++;
					JE_playSampleNum(S_CURSOR);
				}
				else
				{
					confirmed = true;
					done = true;
					JE_playSampleNum(S_SELECT);
				}
			}

			/* RED: Backspace / delete */
			if (pressed & HS_BTN_RED)
			{
				/* Check if there are any non-space characters to the right of cursor */
				bool has_right = false;
				for (int i = cursor + 1; i < num_slots; i++)
				{
					if (slots[i] != 0)
					{
						has_right = true;
						break;
					}
				}

				if (slots[cursor] != 0 && has_right)
				{
					/* Delete character in place and shift trailing chars left */
					for (int i = cursor; i < num_slots - 1; i++)
						slots[i] = slots[i + 1];
					slots[num_slots - 1] = 0;
					JE_playSampleNum(S_CLICK);
				}
				else if (slots[cursor] != 0)
				{
					/* Clear active slot so user can re-roll or press RED again to step left */
					slots[cursor] = 0;
					JE_playSampleNum(S_CLICK);
				}
				else if (cursor > 0)
				{
					/* Active slot is already blank: step left and clear previous slot */
					cursor--;
					slots[cursor] = 0;
					JE_playSampleNum(S_CLICK);
				}
			}

			/* START: Confirm immediately from any slot */
			if (pressed & HS_BTN_START)
			{
				confirmed = true;
				done = true;
				JE_playSampleNum(S_SELECT);
			}

			/* BLUE: Cancel */
			if (pressed & HS_BTN_BLUE)
			{
				confirmed = false;
				done = true;
				JE_playSampleNum(S_SPRING);
			}
		}

		if (opts->is_highscore && !playing)
			play_song(31);

		render_tumbler(opts, bg_snap, slots, num_slots, cursor, vdir, frame_tick++);
		JE_showVGA();
		delayUntilElapsed();
	}

	/* Restore Save Game backdrop cleanly before returning */
	if (orig_snap)
	{
		memcpy(VGAScreen->pixels, orig_snap, snap_bytes);
		JE_showVGA();
		free(orig_snap);
	}
	if (bg_snap)
		free(bg_snap);

	/* Clear bottom hardware status bar hint and absorb exit button edge */
	hs_video_set_status(NULL, 0);
	hs_sdl_sync_buttons();

	if (confirmed)
	{
		int end = num_slots;
		while (end > 0 && slots[end - 1] == 0)
			end--;

		for (int i = 0; i < end; i++)
			out_buf[i] = k_charset[slots[i]];
		out_buf[end] = '\0';
	}

	return confirmed;
}
