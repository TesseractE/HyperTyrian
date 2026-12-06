#include "hs_cpu_p2.h"
#include "hs_input.h"
#include "hs_video.h"

#include "demo.h"
#include "mainint.h"
#include "network.h"
#include "nortsong.h"
#include "nortvars.h"
#include "sndmast.h"
#include "tyrian2.h"
#include "varz.h"

#include <stdio.h>
#include <stdlib.h>

extern bool hs_sdl_is_ingame(void);

typedef enum
{
	HS_P2_LOOSE = 0,
	HS_P2_TIGHT = 1,
} hs_p2_formation_t;

static hs_p2_formation_t s_formation = HS_P2_LOOSE;
static bool s_want_merge = false;
static bool s_was_linked = false;
static int  s_prev_cpu_state = -1; /* -1 = uninitialized, 0 = human pad 2, 1 = cpu */
static unsigned int s_tick = 0;

/* Target lock hysteresis, loose-side anti-pinning, bullet dodge, and turret tracking */
static int   s_target_idx = -1;
static int   s_loose_side = 1;       /* +1 = right half, -1 = left half */
static int   s_crossing_frames = 0;  /* >0 while arcing around P1 to open side */
static int   s_dodge_dir = 0;
static int   s_dodge_hold = 0;
static float s_turret_angle = 3.1415927f;

bool hs_cpu_p2_active(void)
{
	if (!twoPlayerMode || playDemo || endLevel || isNetworkGame || !hs_sdl_is_ingame())
		return false;
	if (inputDevice[1] == 2)
		return true;
	const hs_pad_t *p2 = hs_input_pad(1);
	return (p2 == NULL || !p2->ok);
}

void hs_cpu_p2_reset(void)
{
	s_formation = HS_P2_LOOSE;
	s_want_merge = false;
	s_was_linked = false;
	s_prev_cpu_state = -1;
	s_tick = 0;
	s_target_idx = -1;
	s_loose_side = 1;
	s_crossing_frames = 0;
	s_dodge_dir = 0;
	s_dodge_hold = 0;
	s_turret_angle = 3.1415927f;
}

void hs_cpu_p2_poll_hotplug(void)
{
	if (!twoPlayerMode || playDemo || endLevel || isNetworkGame || !hs_sdl_is_ingame() || inputDevice[1] == 2)
	{
		s_prev_cpu_state = -1;
		return;
	}

	const hs_pad_t *p2 = hs_input_pad(1);
	int cpu_now = (p2 == NULL || !p2->ok) ? 1 : 0;

	if (s_prev_cpu_state != -1 && cpu_now != s_prev_cpu_state)
	{
		if (cpu_now)
		{
			/* Pad 2 unplugged mid-mission: hand off cleanly to CPU wingman */
			s_want_merge = twoPlayerLinked;
			s_was_linked = twoPlayerLinked;
			s_target_idx = -1;
			s_crossing_frames = 0;
			s_dodge_hold = 0;
			s_dodge_dir = 0;
			hs_video_toast("P2 UNPLUGGED: CPU PILOT ON", hs_rgb565(130, 220, 255), 2200);
		}
		else
		{
			/* Pad 2 plugged back in: yield immediately to human player 2 */
			s_want_merge = false;
			s_was_linked = twoPlayerLinked;
			hs_video_toast("P2 CONTROLLER CONNECTED", hs_rgb565(140, 255, 160), 2200);
		}
	}
	s_prev_cpu_state = cpu_now;
}

void hs_cpu_p2_set_loose(void)
{
	if (!hs_cpu_p2_active())
		return;
	s_formation = HS_P2_LOOSE;
	s_target_idx = -1;
	s_crossing_frames = 0;
	s_loose_side = (player[0].is_alive && player[0].x >= 148) ? -1 : 1;
	hs_video_toast(twoPlayerLinked ? "P2 TURRET: FLANK FIRE" : "P2 CPU: LOOSE FORMATION",
	               hs_rgb565(130, 220, 255), 1800);
}

void hs_cpu_p2_set_tight(void)
{
	if (!hs_cpu_p2_active())
		return;
	s_formation = HS_P2_TIGHT;
	s_target_idx = -1;
	s_crossing_frames = 0;
	hs_video_toast(twoPlayerLinked ? "P2 TURRET: FOCUS / CHARGE" : "P2 CPU: TIGHT FORMATION",
	               hs_rgb565(255, 225, 110), 1800);
}

void hs_cpu_p2_toggle_merge(void)
{
	if (!hs_cpu_p2_active() || galagaMode)
		return;
	s_want_merge = !s_want_merge;
	s_target_idx = -1;
	s_crossing_frames = 0;
	hs_video_toast(s_want_merge ? "P2 CPU: STEEL DRAGON MERGE!" : "P2 CPU: DETACH",
	               hs_rgb565(140, 255, 160), 1800);
}

void hs_cpu_p2_toggle_weapon_mode(void)
{
	if (!hs_cpu_p2_active() || !player[1].is_alive)
		return;

	JE_word modes = JE_portConfigs();
	if (modes <= 1)
	{
		JE_playSampleNum(S_CLINK);
		hs_video_toast("P2 WEAPON: SINGLE MODE", hs_rgb565(180, 200, 220), 1400);
		return;
	}

	shotMultiPos[SHOT_REAR] = 0;
	if (++player[1].weapon_mode > modes)
		player[1].weapon_mode = 1;

	JE_playSampleNum(S_CLICK);
	char msg[48];
	snprintf(msg, sizeof(msg), "P2 WEAPON MODE %u/%u",
	         (unsigned)player[1].weapon_mode, (unsigned)modes);
	hs_video_toast(msg, hs_rgb565(255, 195, 110), 1600);
}

static int clamp_int(int v, int lo, int hi)
{
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

/* Fast 64-direction integer-indexed atan2(dx, dy) in [0, 2*PI) matching
 * OpenTyrian's linkGunDirec convention (sin=dx, cos=dy; PI = straight up).
 * Avoids heavy software libm atan2f() on S+Core 7. */
static float fast_atan2_rad(int dx, int dy)
{
	static const float k_atan8[9] = {
		0.000000f, 0.124355f, 0.244979f, 0.358771f, 0.463648f,
		0.558599f, 0.643501f, 0.718830f, 0.785398f
	};
	const float k_half_pi = 1.5707963f;
	const float k_pi      = 3.1415927f;
	const float k_two_pi  = 6.2831853f;

	int ax = (dx < 0) ? -dx : dx;
	int ay = (dy < 0) ? -dy : dy;
	if (ax == 0 && ay == 0)
		return k_pi;

	float q;
	if (ax <= ay)
	{
		int idx = (ax * 8 + (ay >> 1)) / ay;
		if (idx > 8) idx = 8;
		q = k_atan8[idx];
	}
	else
	{
		int idx = (ay * 8 + (ax >> 1)) / ax;
		if (idx > 8) idx = 8;
		q = k_half_pi - k_atan8[idx];
	}

	if (dx >= 0)
		return (dy >= 0) ? q : (k_pi - q);
	else
		return (dy < 0) ? (k_pi + q) : (k_two_pi - q);
}

/* Smoothly rotate turret angle toward target along shortest arc */
static float step_turret_angle(float cur, float target, float max_step)
{
	const float k_pi     = 3.1415927f;
	const float k_two_pi = 6.2831853f;
	float diff = target - cur;
	while (diff >  k_pi) diff -= k_two_pi;
	while (diff < -k_pi) diff += k_two_pi;
	if (diff >  max_step) diff =  max_step;
	if (diff < -max_step) diff = -max_step;
	cur += diff;
	if (cur >= k_two_pi) cur -= k_two_pi;
	if (cur <  0.0f)     cur += k_two_pi;
	return cur;
}

static bool boss_is_active(void)
{
	return (boss_bar[0].link_num > 0 || boss_bar[1].link_num > 0);
}

static bool is_boss_enemy(int idx)
{
	JE_byte ln = enemy[idx].linknum;
	if (ln == 0)
		return false;
	return ((boss_bar[0].link_num > 0 && ln == boss_bar[0].link_num) ||
	        (boss_bar[1].link_num > 0 && ln == boss_bar[1].link_num));
}

/* Returns true if enemy slot i is a real, on-screen, damageable target */
static bool is_damageable_target(int i)
{
	if (enemyAvail[i] != 0)
		return false;
	if (enemy[i].scoreitem || enemy[i].armorleft == 255 || enemy[i].armorleft == 0)
		return false;
	int ex = enemy[i].ex;
	int ey = enemy[i].ey;
	return (ex >= 16 && ex <= 276 && ey >= -8 && ey <= 184);
}

void hs_cpu_p2_update(Player *p2,
                      JE_integer *mouseXC,
                      JE_integer *mouseYC,
                      JE_boolean button[4],
                      bool *link_gun_analog,
                      float *link_gun_angle)
{
	if (!hs_cpu_p2_active() || !p2->is_alive)
		return;

	/* If Steel Dragon unlinked externally (e.g. P1 died), sync s_want_merge off
	 * so CPU P2 does not immediately force a re-merge. */
	if (s_was_linked && !twoPlayerLinked)
	{
		s_want_merge = false;
		s_crossing_frames = 0;
		s_dodge_hold = 0;
		s_dodge_dir = 0;
	}
	s_was_linked = twoPlayerLinked;

	s_tick++;
	button[0] = false;
	button[1] = false;
	button[2] = false;
	button[3] = false;
	*mouseXC = 0;
	*mouseYC = 0;

	const hs_pad_t *pad1 = hs_input_pad(0);
	bool p1_firing = (pad1 && pad1->ok && (pad1->buttons & HS_BTN_GREEN) != 0);

	/* =====================================================================
	 * MODE A: STEEL DRAGON LINKED TURRET (twoPlayerLinked == true)
	 * ===================================================================== */
	if (twoPlayerLinked)
	{
		if (!s_want_merge && !galagaMode)
		{
			/* Detach cleanly: OpenTyrian unlinks when P2 moves without firing. */
			*mouseXC = 8;
			button[0] = false;
			return;
		}

		int cx = p2->x;
		int cy = p2->y;
		bool boss = boss_is_active();
		bool close_threat = false;

		int close_dx = 0;
		int close_dy = -100;
		int close_d2 = 0x7FFFFFFF;

		/* Compute boss center X (when a boss is present) so Flank mode
		 * explicitly recognizes outer boss parts like claws/wings! */
		int boss_sum_x = 0, boss_cnt = 0;
		if (boss)
		{
			for (int i = 0; i < 100; i++)
			{
				if (is_damageable_target(i) && is_boss_enemy(i))
				{
					boss_sum_x += enemy[i].ex;
					boss_cnt++;
				}
			}
		}
		int boss_cx = (boss_cnt > 0) ? (boss_sum_x / boss_cnt) : cx;

		/* Tiered target search:
		 *  - Flank/Loose: strongly prefer targets outside P1's wide center lane
		 *    (|ex - cx| >= 34 or behind ship, or outer boss claws |ex - boss_cx| >= 22).
		 *  - Tight/Focus: prefer targets ahead of P1 (prioritizing boss core/parts). */
		int best_idx = -1;
		int best_dx = 0;
		int best_dy = -100;
		int best_score = 0x7FFFFFFF;

		/* Fallback target if Flank mode finds ONLY center-lane targets (e.g. solo boss core) */
		int fb_idx = -1;
		int fb_dx = 0;
		int fb_dy = -100;
		int fb_score = 0x7FFFFFFF;

		for (int i = 0; i < 100; i++)
		{
			if (!is_damageable_target(i))
				continue;

			int ex = enemy[i].ex;
			int ey = enemy[i].ey;
			int dx = ex - cx;
			int dy = ey - cy;
			int d2 = dx * dx + dy * dy;

			/* Any damageable enemy or destructible missile getting close interrupts charge shot. */
			if (d2 < 72 * 72)
			{
				close_threat = true;
				if (d2 < close_d2)
				{
					close_d2 = d2;
					close_dx = dx;
					close_dy = dy;
				}
			}

			int sticky = (i == s_target_idx) ? -35 : 0;

			if (s_formation == HS_P2_TIGHT)
			{
				/* Focus straight ahead (prefer targets in front of P1 & boss parts). */
				if (dy > 24)
					continue;
				int boss_bonus = (boss && is_boss_enemy(i)) ? -140 : 0;
				int score = abs(dx) * 3 + abs(dy) + boss_bonus + sticky;
				if (score < best_score)
				{
					best_score = score;
					best_idx = i;
					best_dx = dx;
					best_dy = dy;
				}
			}
			else
			{
				/* Flank turret: strictly prioritize enemies OUTSIDE P1's wide front corridor,
				 * plus outer boss limbs/claws (e.g. Ep 1 Boss claws)! */
				bool in_p1_front_lane = (abs(dx) < 34 && dy < 16);
				bool is_outer_boss_part = (boss && is_boss_enemy(i) && abs(ex - boss_cx) >= 22);
				int dist_term = (d2 >> 7);

				if (!in_p1_front_lane || is_outer_boss_part)
				{
					int claw_bonus = is_outer_boss_part ? -90 : 0;
					int lane_pen   = in_p1_front_lane ? 140 : 0;
					int score = dist_term + claw_bonus + lane_pen + sticky;
					if (score < best_score)
					{
						best_score = score;
						best_idx = i;
						best_dx = dx;
						best_dy = dy;
					}
				}
				else if (boss && is_boss_enemy(i))
				{
					/* Fallback only for a remaining boss target if all flanks/claws are clear */
					int score = dist_term + sticky;
					if (score < fb_score)
					{
						fb_score = score;
						fb_idx = i;
						fb_dx = dx;
						fb_dy = dy;
					}
				}
			}
		}

		if (best_idx < 0 && fb_idx >= 0)
		{
			best_idx = fb_idx;
			best_dx = fb_dx;
			best_dy = fb_dy;
		}
		s_target_idx = best_idx;

		/* Tight + Boss active + no close-range threat => charge up & fire Charge Shot! */
		if (s_formation == HS_P2_TIGHT && boss && !close_threat)
		{
			float desired = (best_idx >= 0) ? fast_atan2_rad(best_dx, best_dy) : 3.1415927f;
			s_turret_angle = step_turret_angle(s_turret_angle, desired, 0.25f);
			*link_gun_analog = true;
			*link_gun_angle = s_turret_angle;
			if (chargeLevel < chargeMax)
			{
				/* Hold fire off & zero movement so OpenTyrian charges without unlinking. */
				button[0] = false;
				*mouseXC = 0;
				*mouseYC = 0;
			}
			else
			{
				/* Unleash full charge shot! */
				button[0] = true;
				*mouseXC = 4;
			}
			return;
		}

		/* Only fire when there is an actual target to shoot at!
		 * (When idle, hold fire with mouseXC=0, mouseYC=0 so Steel Dragon stays linked.) */
		bool have_shot = (best_idx >= 0) || (close_threat && s_formation == HS_P2_TIGHT);
		if (!have_shot)
		{
			button[0] = false;
			*mouseXC = 0;
			*mouseYC = 0;
			return;
		}

		float desired_angle = (close_threat && s_formation == HS_P2_TIGHT)
			? fast_atan2_rad(close_dx, close_dy)
			: fast_atan2_rad(best_dx, best_dy);
		s_turret_angle = step_turret_angle(s_turret_angle, desired_angle, 0.22f);

		*link_gun_analog = true;
		*link_gun_angle = s_turret_angle;
		button[0] = true;
		*mouseXC = 4; /* non-zero delta so OpenTyrian applies link_gun_angle */
		return;
	}

	/* =====================================================================
	 * MODE B: FREE FLIGHT (!twoPlayerLinked)
	 * ===================================================================== */
	int p1x = player[0].is_alive ? player[0].x : 148;
	int p1y = player[0].is_alive ? player[0].y : 150;

	/* 1. Merge maneuver: glide smoothly onto P1 to trigger Steel Dragon link */
	if (s_want_merge && player[0].is_alive && !galagaMode)
	{
		int dx = p1x - p2->x;
		int dy = p1y - p2->y;
		if (abs(dx) < 8 && abs(dy) < 8)
		{
			/* Zero delta while overlapping P1 triggers twoPlayerLinked = true */
			*mouseXC = 0;
			*mouseYC = 0;
			button[0] = p1_firing;
			return;
		}
		int mx = clamp_int((dx + ((dx > 0) ? 1 : -1)) / 2, -6, 6);
		int my = clamp_int((dy + ((dy > 0) ? 1 : -1)) / 2, -6, 6);
		*mouseXC = (JE_integer)(mx * 4);
		*mouseYC = (JE_integer)(my * 4);
		button[0] = p1_firing;
		return;
	}

	/* 2. Scan enemies for:
	 *    - firing awareness (any_enemy_ahead / enemy_in_sights)
	 *    - urgent collision threats (enemy body / indestructible obstacle)
	 *    - Loose-mode target selection (outside P1's lane + outer boss claws) */
	bool boss = boss_is_active();
	int boss_sum_x = 0, boss_cnt = 0;
	if (boss)
	{
		for (int i = 0; i < 100; i++)
		{
			if (is_damageable_target(i) && is_boss_enemy(i))
			{
				boss_sum_x += enemy[i].ex;
				boss_cnt++;
			}
		}
	}
	int boss_cx = (boss_cnt > 0) ? (boss_sum_x / boss_cnt) : 148;

	int best_idx = -1;
	int best_tx = p2->x;
	int best_tscore = 0x7FFFFFFF;
	int fb_idx = -1;
	int fb_tx = p2->x;
	int fb_tscore = 0x7FFFFFFF;

	bool any_enemy_ahead = false;
	bool enemy_in_sights = false;
	int body_dx_sum = 0;
	int body_dy_sum = 0;
	bool body_danger = false;

	for (int i = 0; i < 100; i++)
	{
		if (enemyAvail[i] != 0 || enemy[i].scoreitem)
			continue;

		int ex = enemy[i].ex;
		int ey = enemy[i].ey;

		/* Only dodge enemy bodies/obstacles that are actually close to colliding */
		int bdx = p2->x - ex;
		int bdy = p2->y - ey;
		if (abs(bdx) < 20 && abs(bdy) < 20)
		{
			body_danger = true;
			body_dx_sum += (bdx >= 0) ? 1 : -1;
			body_dy_sum += (bdy >= 0) ? 1 : -1;
		}

		/* Only target damageable enemies on-screen */
		if (enemy[i].armorleft == 255 || enemy[i].armorleft == 0)
			continue;
		if (ex < 24 || ex > 268 || ey < -4 || ey > 168)
			continue;

		if (ey < p2->y + 12)
		{
			any_enemy_ahead = true;
			if (abs(ex - p2->x) < 34)
				enemy_in_sights = true;
		}

		/* Loose / Flank target acquisition (strong sticky lock prevents wandering!) */
		if (s_formation == HS_P2_LOOSE)
		{
			bool in_p1_lane = (abs(ex - p1x) < 40 && ey < p1y + 16);
			bool is_outer_boss = (boss && is_boss_enemy(i) && abs(ex - boss_cx) >= 22);
			int sticky = (i == s_target_idx) ? -90 : 0;

			if (!in_p1_lane || is_outer_boss)
			{
				int claw_bonus = is_outer_boss ? -85 : 0;
				int lane_pen   = in_p1_lane ? 140 : 0;
				/* Mild preference for targets on our current open side */
				int side_pen   = ((s_loose_side > 0 && ex < p1x) || (s_loose_side < 0 && ex > p1x)) ? 55 : 0;
				int score = abs(ex - p2->x) + ((170 - ey) >> 1) + claw_bonus + lane_pen + side_pen + sticky;
				if (score < best_tscore)
				{
					best_tscore = score;
					best_idx = i;
					best_tx = ex;
				}
			}
			else if (boss && is_boss_enemy(i))
			{
				int score = abs(ex - p2->x) + sticky;
				if (score < fb_tscore)
				{
					fb_tscore = score;
					fb_idx = i;
					fb_tx = ex;
				}
			}
		}
	}

	/* 3. Trajectory-aware bullet danger check: only react to shots actually
	 *    heading into P2's hitbox (eliminates random jitter from harmless shots!) */
	int bullet_side_bias = 0;
	bool bullet_danger = false;
	for (int z = 0; z < ENEMY_SHOT_MAX; z++)
	{
		if (enemyShotAvail[z])
			continue;
		int sx = enemyShot[z].sx;
		int sy = enemyShot[z].sy;
		int dy = p2->y - sy;
		if (dy < -4 || dy > 34)
			continue;

		int dx_now = p2->x - sx;
		int pred_x = sx + enemyShot[z].sxm * 4;
		int dx_pred = p2->x - pred_x;
		/* Ignore shots clearly moving away vertically */
		if (dy > 6 && enemyShot[z].sym < 0)
			continue;
		if (abs(dx_now) < 15 || abs(dx_pred) < 15)
		{
			bullet_danger = true;
			int ref_dx = (abs(dx_pred) < abs(dx_now)) ? dx_pred : dx_now;
			bullet_side_bias += (ref_dx >= 0) ? 1 : -1;
		}
	}

	bool urgent_dodge = body_danger || bullet_danger;
	if (urgent_dodge)
	{
		int raw_dir = (bullet_side_bias + body_dx_sum >= 0) ? 1 : -1;
		if (s_dodge_hold <= 0)
		{
			if (p2->x < 72)       s_dodge_dir = 1;
			else if (p2->x > 224) s_dodge_dir = -1;
			else                  s_dodge_dir = raw_dir;
			s_dodge_hold = 6;
		}
		else
		{
			if (p2->x < 56)       s_dodge_dir = 1;
			else if (p2->x > 240) s_dodge_dir = -1;
		}
	}
	else if (s_dodge_hold > 0)
	{
		s_dodge_hold--;
		if (s_dodge_hold == 0)
			s_dodge_dir = 0;
	}

	/* 4. Formation-specific critically-damped steering (zero oscillation!) */
	int fx = 0;
	int fy = 0;

	if (s_formation == HS_P2_TIGHT)
	{
		/* TIGHT FORMATION: Lock tightly directly behind P1 so P2 mirrors every
		 * move P1 makes with only a tiny smooth follow delay and ZERO overshoot! */
		int goal_x, goal_y;
		if (p1y <= 136)
		{
			goal_x = clamp_int(p1x, 44, 252);
			goal_y = p1y + 22;
		}
		else
		{
			/* When P1 hugs the bottom border, tuck tightly beside P1 */
			int side = (p1x > 148) ? -24 : 24;
			goal_x = clamp_int(p1x + side, 44, 252);
			goal_y = 158;
		}

		/* Brief sidestep only for imminent direct hit, then immediately snap back */
		if (urgent_dodge && s_dodge_dir != 0)
			goal_x = clamp_int(goal_x + s_dodge_dir * 20, 44, 252);

		int err_x = goal_x - p2->x;
		int err_y = goal_y - p2->y;
		/* First-order exponential tracking: |step| <= |err| ALWAYS -> zero overshoot!
		 * Max 7 px/frame matches P1's full analog/digital speed. */
		if (err_x != 0)
			fx = clamp_int((err_x + ((err_x > 0) ? 1 : -1)) / 2, -7, 7);
		if (err_y != 0)
			fy = clamp_int((err_y + ((err_y > 0) ? 1 : -1)) / 2, -6, 6);

		/* Prevent accidental auto-merge if P1 rapidly backs straight onto P2 */
		if (!s_want_merge && player[0].is_alive)
		{
			int nx = p2->x + fx;
			int ny = p2->y + fy;
			if (abs(nx - p1x) < 12 && abs(ny - p1y) < 14)
			{
				if (p2->y < 150)
					fy = clamp_int((p1y + 18) - p2->y, 2, 6);
				else
					fx = (p2->x >= p1x) ? 5 : -5;
			}
		}
	}
	else
	{
		/* LOOSE FORMATION:
		 *  - Proactively switch sides around P1 BEFORE getting pinned to an edge!
		 *  - Calmly line up under a target and hold steady until it is destroyed. */
		if (player[0].is_alive)
		{
			bool p1_in_right  = (p1x > 168);
			bool p1_in_left   = (p1x < 128);
			bool pinned_right = (p2->x > 192 && p1x > p2->x - 72 && p1x <= p2->x + 16);
			bool pinned_left  = (p2->x < 104 && p1x < p2->x + 72 && p1x >= p2->x - 16);

			if ((s_loose_side > 0 && (p1_in_right || pinned_right)) ||
			    (s_loose_side < 0 && (p1_in_left  || pinned_left)))
			{
				s_loose_side = -s_loose_side;
				s_target_idx = -1;
				s_crossing_frames = 22;
			}
		}

		if (s_crossing_frames > 0)
			s_crossing_frames--;

		int idle_x = (s_loose_side > 0) ? 208 : 88;
		int goal_x = idle_x;
		int goal_y = 148;
		bool has_target = false;

		if (s_crossing_frames > 0)
		{
			/* Arc smoothly above or below P1 to reach the wide-open opposite half */
			goal_x = idle_x;
			goal_y = (p1y > 106) ? clamp_int(p1y - 36, 52, 112) : clamp_int(p1y + 36, 96, 158);
			if ((s_loose_side > 0 && p2->x > p1x + 48) ||
			    (s_loose_side < 0 && p2->x < p1x - 48))
				s_crossing_frames = 0;
		}
		else if (best_idx >= 0)
		{
			s_target_idx = best_idx;
			goal_x = clamp_int(best_tx, 46, 250);
			has_target = true;
		}
		else if (fb_idx >= 0)
		{
			s_target_idx = fb_idx;
			goal_x = clamp_int(fb_tx, 46, 250);
			has_target = true;
		}
		else
		{
			s_target_idx = -1;
		}

		/* If heading toward a target on the other side of P1, arc vertically past P1 */
		if (player[0].is_alive &&
		    ((p2->x < p1x && goal_x > p1x - 16) || (p2->x > p1x && goal_x < p1x + 16)) &&
		    abs(p2->y - p1y) < 30)
		{
			goal_y = (p1y > 106) ? clamp_int(p1y - 34, 52, 112) : clamp_int(p1y + 34, 96, 158);
		}

		int err_x = goal_x - p2->x;
		int err_y = goal_y - p2->y;

		if (urgent_dodge && s_dodge_dir != 0)
		{
			fx = s_dodge_dir * 4;
			if (body_danger && body_dy_sum != 0)
				fy = (body_dy_sum > 0) ? 3 : -3;
		}
		else if (s_crossing_frames > 0)
		{
			/* Brisk, smooth arc across to the open half */
			if (abs(err_x) > 4)
				fx = clamp_int((err_x + ((err_x > 0) ? 2 : -2)) / 3, -5, 5);
			if (abs(err_y) > 4)
				fy = clamp_int((err_y + ((err_y > 0) ? 2 : -2)) / 3, -4, 4);
		}
		else
		{
			/* Calm, steady line-up: hold dead still once lined up on target (<=10px)
			 * or resting near idle anchor (<=12px) so P2 feels composed & purposeful! */
			int dead_x = has_target ? 10 : 12;
			int dead_y = 10;
			if (abs(err_x) > dead_x)
				fx = clamp_int((err_x + ((err_x > 0) ? 2 : -2)) / 3, -4, 4);
			if (abs(err_y) > dead_y)
				fy = clamp_int((err_y + ((err_y > 0) ? 2 : -2)) / 3, -3, 3);
		}

		/* Final anti-accidental-merge guard */
		if (!s_want_merge && player[0].is_alive)
		{
			int nx = p2->x + fx;
			int ny = p2->y + fy;
			if (abs(nx - p1x) < 14 && abs(ny - p1y) < 14)
			{
				fy = (p2->y >= p1y && p2->y < 150) ? 4 : -4;
				fx = (s_loose_side > 0) ? 4 : -4;
			}
		}
	}

	/* Keep inside safe playfield bounds */
	if (p2->x + fx < 44)  fx = 44 - p2->x;
	if (p2->x + fx > 252) fx = 252 - p2->x;
	if (p2->y + fy < 36)  fy = 36 - p2->y;
	if (p2->y + fy > 158) fy = 158 - p2->y;

	*mouseXC = (JE_integer)(fx * 4);
	*mouseYC = (JE_integer)(fy * 4);

	/* 5. Disciplined firing: fire ONLY when an enemy is lined up in front of P2,
	 *    OR when P1 is actively firing and there are enemies ahead! */
	button[0] = enemy_in_sights || (p1_firing && any_enemy_ahead);
}
