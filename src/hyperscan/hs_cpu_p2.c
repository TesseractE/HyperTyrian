#include "hs_cpu_p2.h"
#include "hs_input.h"
#include "hs_video.h"

#include "demo.h"
#include "mainint.h"
#include "network.h"
#include "nortvars.h"
#include "tyrian2.h"
#include "varz.h"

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
	hs_video_toast(twoPlayerLinked ? "P2 TURRET: FLANK FIRE" : "P2 CPU: LOOSE FORMATION",
	               hs_rgb565(130, 220, 255), 1800);
}

void hs_cpu_p2_set_tight(void)
{
	if (!hs_cpu_p2_active())
		return;
	s_formation = HS_P2_TIGHT;
	hs_video_toast(twoPlayerLinked ? "P2 TURRET: FOCUS / CHARGE" : "P2 CPU: TIGHT FORMATION",
	               hs_rgb565(255, 225, 110), 1800);
}

void hs_cpu_p2_toggle_merge(void)
{
	if (!hs_cpu_p2_active() || galagaMode)
		return;
	s_want_merge = !s_want_merge;
	hs_video_toast(s_want_merge ? "P2 CPU: STEEL DRAGON MERGE!" : "P2 CPU: DETACH",
	               hs_rgb565(140, 255, 160), 1800);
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

void hs_cpu_p2_update(Player *p2,
                      JE_integer *mouseXC,
                      JE_integer *mouseYC,
                      JE_boolean button[4],
                      bool *link_gun_analog,
                      float *link_gun_angle)
{
	if (!hs_cpu_p2_active() || !p2->is_alive)
		return;

	/* If P1 detached Steel Dragon (RED/BLUE) or died, sync s_want_merge off
	 * so CPU P2 does not immediately force a re-merge. */
	if (s_was_linked && !twoPlayerLinked)
		s_want_merge = false;
	s_was_linked = twoPlayerLinked;

	s_tick++;
	button[0] = false;
	button[1] = false;
	button[2] = false;
	button[3] = false;
	*mouseXC = 0;
	*mouseYC = 0;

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

		int best_dx = 0;
		int best_dy = -100;
		int best_score = 0x7FFFFFFF;
		bool found_target = false;

		int close_dx = 0;
		int close_dy = -100;
		int close_d2 = 0x7FFFFFFF;

		for (int i = 0; i < 100; i++)
		{
			if (enemyAvail[i] != 0)
				continue;
			/* Skip collectible pickups (coins, powerups, orbs, datacubes) and indestructible walls */
			if (enemy[i].scoreitem || enemy[i].armorleft == 255)
				continue;

			int ex = enemy[i].ex;
			int ey = enemy[i].ey;
			if (ex < 16 || ex > 276 || ey < -12 || ey > 186)
				continue;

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

			if (s_formation == HS_P2_TIGHT)
			{
				/* Focus straight ahead (prefer active boss parts & enemies in front of the ship). */
				if (dy > 24)
					continue;
				int boss_bonus = (boss && is_boss_enemy(i)) ? -140 : 0;
				int score = abs(dx) * 3 + abs(dy) + boss_bonus;
				if (score < best_score)
				{
					best_score = score;
					best_dx = dx;
					best_dy = dy;
					found_target = true;
				}
			}
			else
			{
				/* Loose turret: focus fire AWAY from the nose (flanks / rear / off-axis). */
				int off_axis_bonus = (abs(dx) >= 28 || dy > 0) ? 0 : 120;
				int score = (d2 >> 6) + off_axis_bonus;
				if (score < best_score)
				{
					best_score = score;
					best_dx = dx;
					best_dy = dy;
					found_target = true;
				}
			}
		}

		/* Tight + Boss active + no close-range threat => charge up & fire Charge Shot! */
		if (s_formation == HS_P2_TIGHT && boss && !close_threat)
		{
			*link_gun_analog = true;
			*link_gun_angle = found_target ? fast_atan2_rad(best_dx, best_dy) : 3.1415927f;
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
				*mouseXC = 4; /* non-zero delta updates linkGunDirec */
			}
			return;
		}

		/* Normal turret rapid fire (if close threat interrupted charge shot, aim straight at it) */
		*link_gun_analog = true;
		if (close_threat && s_formation == HS_P2_TIGHT)
		{
			*link_gun_angle = fast_atan2_rad(close_dx, close_dy);
		}
		else if (found_target)
		{
			*link_gun_angle = fast_atan2_rad(best_dx, best_dy);
		}
		else if (s_formation == HS_P2_TIGHT)
		{
			*link_gun_angle = 3.1415927f; /* straight ahead */
		}
		else
		{
			/* Gentle outward flank sweep when no flanking target is present */
			*link_gun_angle = (s_tick & 64u) ? 2.0420352f : 4.2411501f;
		}

		button[0] = true;
		*mouseXC = 4; /* non-zero delta so OpenTyrian applies link_gun_angle */
		return;
	}

	/* =====================================================================
	 * MODE B: FREE FLIGHT (!twoPlayerLinked)
	 * ===================================================================== */
	int p1x = player[0].is_alive ? player[0].x : 148;
	int p1y = player[0].is_alive ? player[0].y : 150;

	/* 1. Merge maneuver: fly directly onto P1 at full speed to trigger Steel Dragon link */
	if (s_want_merge && player[0].is_alive && !galagaMode)
	{
		int dx = p1x - p2->x;
		int dy = p1y - p2->y;
		if (abs(dx) < 8 && abs(dy) < 8)
		{
			/* Zero delta while overlapping P1 triggers twoPlayerLinked = true */
			*mouseXC = 0;
			*mouseYC = 0;
			button[0] = true;
			return;
		}
		*mouseXC = (JE_integer)(clamp_int(dx, -5, 5) * 4);
		*mouseYC = (JE_integer)(clamp_int(dy, -5, 5) * 4);
		button[0] = true;
		return;
	}

	/* 2. Desired formation anchor */
	int goal_x, goal_y;
	if (s_formation == HS_P2_TIGHT)
	{
		/* Tight wingman: stay close beside P1 to focus firepower */
		int side = (p1x > 196) ? -30 : 30;
		goal_x = clamp_int(p1x + side, 46, 250);
		goal_y = clamp_int(p1y + 4, 40, 156);
	}
	else
	{
		/* Loose formation: stay on the opposite half of the screen from P1 */
		goal_x = (p1x < 148) ? 208 : 88;
		goal_y = 148;
	}

	/* 3. Track a damageable enemy target appropriate for current formation */
	int target_x = goal_x;
	bool any_enemy = false;
	int best_tscore = 0x7FFFFFFF;
	int dodge_x = 0;
	int dodge_y = 0;

	for (int i = 0; i < 100; i++)
	{
		if (enemyAvail[i] != 0)
			continue;
		/* Never dodge away from or shoot at collectible pickups! */
		if (enemy[i].scoreitem)
			continue;

		int ex = enemy[i].ex;
		int ey = enemy[i].ey;

		/* Dodge very close enemy bodies AND indestructible obstacles */
		int bdx = p2->x - ex;
		int bdy = p2->y - ey;
		if (abs(bdx) < 24 && abs(bdy) < 24)
		{
			dodge_x += (bdx >= 0) ? 4 : -4;
			dodge_y += (bdy >= 0) ? 3 : -3;
		}

		/* Only target damageable enemies for gunfire */
		if (enemy[i].armorleft == 255)
			continue;
		if (ex < 28 || ex > 264 || ey < 0 || ey > 165)
			continue;
		any_enemy = true;

		if (s_formation == HS_P2_TIGHT)
		{
			/* Focus enemies near P1's lane */
			int score = abs(ex - p1x) * 2 + (170 - ey);
			if (score < best_tscore)
			{
				best_tscore = score;
				target_x = clamp_int(ex, p1x - 42, p1x + 42);
			}
		}
		else
		{
			/* Loose: prefer enemies away from P1 */
			int near_p1_pen = (abs(ex - p1x) < 44) ? 160 : 0;
			int score = abs(ex - p2->x) + near_p1_pen + ((170 - ey) >> 1);
			if (score < best_tscore)
			{
				best_tscore = score;
				target_x = ex;
			}
		}
	}

	if (any_enemy)
		goal_x = clamp_int(target_x, 46, 250);

	/* 4. Steering + bullet evasion */
	int vx = clamp_int((goal_x - p2->x) / 3, -4, 4);
	int vy = clamp_int((goal_y - p2->y) / 3, -3, 3);

	/* In Loose mode, gently steer away if P1 flies right into P2's space */
	if (s_formation == HS_P2_LOOSE && player[0].is_alive)
	{
		int pdx = p2->x - p1x;
		int pdy = p2->y - p1y;
		if (abs(pdx) < 46 && abs(pdy) < 38)
			vx += (pdx >= 0) ? 3 : -3;
	}

	/* Prevent accidental auto-merge when !s_want_merge if P1 flies onto P2 */
	if (!s_want_merge && player[0].is_alive)
	{
		int pdx = p2->x - p1x;
		int pdy = p2->y - p1y;
		if (abs(pdx) < 10 && abs(pdy) < 10)
			vx = (pdx >= 0) ? 4 : -4;
	}

	/* Dodge incoming enemy shots */
	for (int z = 0; z < ENEMY_SHOT_MAX; z++)
	{
		if (enemyShotAvail[z])
			continue;
		int dx = p2->x - enemyShot[z].sx;
		int dy = p2->y - enemyShot[z].sy;
		if (abs(dx) < 28 && dy > -14 && dy < 44)
		{
			dodge_x += (dx >= 0) ? 4 : -4;
			if (dy < 16)
				dodge_y += 2;
		}
	}

	int fx = clamp_int(vx + dodge_x, -5, 5);
	int fy = clamp_int(vy + dodge_y, -4, 4);

	/* Keep inside safe playfield bounds */
	if (p2->x + fx < 44)  fx = 44 - p2->x;
	if (p2->x + fx > 252) fx = 252 - p2->x;
	if (p2->y + fy < 36)  fy = 36 - p2->y;
	if (p2->y + fy > 158) fy = 158 - p2->y;

	*mouseXC = (JE_integer)(fx * 4);
	*mouseYC = (JE_integer)(fy * 4);

	/* Fire whenever damageable enemies are on screen */
	button[0] = any_enemy;
}
