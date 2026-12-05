#include "hs_cpu_p2.h"
#include "hs_input.h"
#include "hs_video.h"

#include "demo.h"
#include "mainint.h"
#include "nortvars.h"
#include "tyrian2.h"
#include "varz.h"

#include <math.h>
#include <stdlib.h>

typedef enum
{
	HS_P2_LOOSE = 0,
	HS_P2_TIGHT = 1,
} hs_p2_formation_t;

static hs_p2_formation_t s_formation = HS_P2_LOOSE;
static bool s_want_merge = false;
static unsigned int s_tick = 0;

bool hs_cpu_p2_active(void)
{
	if (!twoPlayerMode || playDemo)
		return false;
	const hs_pad_t *p2 = hs_input_pad(1);
	return (p2 == NULL || !p2->ok);
}

void hs_cpu_p2_reset(void)
{
	s_formation = HS_P2_LOOSE;
	s_want_merge = false;
	s_tick = 0;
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

static bool boss_is_active(void)
{
	return (boss_bar[0].link_num > 0 || boss_bar[1].link_num > 0);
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
			*mouseXC = 2;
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

		for (int i = 0; i < 100; i++)
		{
			if (enemyAvail[i] != 0)
				continue;
			int ex = enemy[i].ex;
			int ey = enemy[i].ey;
			if (ex < 16 || ex > 276 || ey < -12 || ey > 186)
				continue;

			int dx = ex - cx;
			int dy = ey - cy;
			int d2 = dx * dx + dy * dy;

			/* Any enemy or destructible missile getting close interrupts charge shot. */
			if (d2 < 72 * 72)
				close_threat = true;

			if (s_formation == HS_P2_TIGHT)
			{
				/* Focus straight ahead (prefer targets in front of the ship). */
				if (dy > 24 && !close_threat)
					continue;
				int score = abs(dx) * 3 + abs(dy);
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
				int score = d2 / 64 + off_axis_bonus;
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
			*link_gun_angle = found_target ? atan2f((float)best_dx, (float)best_dy) : (float)M_PI;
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
				*mouseXC = 1; /* non-zero delta updates linkGunDirec */
			}
			return;
		}

		/* Normal turret firing (rapid fire) */
		*link_gun_analog = true;
		if (found_target)
		{
			*link_gun_angle = atan2f((float)best_dx, (float)best_dy);
		}
		else if (s_formation == HS_P2_TIGHT)
		{
			*link_gun_angle = (float)M_PI; /* straight ahead */
		}
		else
		{
			/* Gentle outward flank sweep when no flanking target is present */
			float sweep = sinf((float)s_tick * 0.06f);
			*link_gun_angle = (sweep >= 0.0f) ? (float)(M_PI * 0.65f) : (float)(M_PI * 1.35f);
		}

		button[0] = true;
		*mouseXC = 1; /* non-zero delta so OpenTyrian applies link_gun_angle */
		return;
	}

	/* =====================================================================
	 * MODE B: FREE FLIGHT (!twoPlayerLinked)
	 * ===================================================================== */
	int p1x = player[0].is_alive ? player[0].x : 148;
	int p1y = player[0].is_alive ? player[0].y : 150;

	/* 1. Merge maneuver: fly directly onto P1 to trigger Steel Dragon link */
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
		*mouseXC = (JE_integer)clamp_int(dx, -5, 5);
		*mouseYC = (JE_integer)clamp_int(dy, -5, 5);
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

	/* 3. Track an enemy target appropriate for current formation */
	int target_x = goal_x;
	bool any_enemy = false;
	int best_tscore = 0x7FFFFFFF;

	for (int i = 0; i < 100; i++)
	{
		if (enemyAvail[i] != 0)
			continue;
		int ex = enemy[i].ex;
		int ey = enemy[i].ey;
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
			int score = abs(ex - p2->x) + near_p1_pen + (170 - ey) / 2;
			if (score < best_tscore)
			{
				best_tscore = score;
				target_x = ex;
			}
		}
	}

	if (any_enemy)
		goal_x = clamp_int(target_x, 46, 250);

	/* 4. Steering + bullet/enemy evasion */
	int vx = clamp_int((goal_x - p2->x) / 3, -4, 4);
	int vy = clamp_int((goal_y - p2->y) / 3, -3, 3);

	/* In Loose mode, gently steer away if P1 flies right into P2's space */
	if (s_formation == HS_P2_LOOSE && player[0].is_alive)
	{
		int pdx = p2->x - p1x;
		int pdy = p2->y - p1y;
		if (abs(pdx) < 46 && abs(pdy) < 38)
		{
			vx += (pdx >= 0) ? 3 : -3;
		}
	}

	/* Dodge incoming enemy shots */
	int dodge_x = 0;
	int dodge_y = 0;
	for (int z = 0; z < ENEMY_SHOT_MAX; z++)
	{
		if (enemyShotAvail[z])
			continue;
		int sx = enemyShot[z].sx;
		int sy = enemyShot[z].sy;
		int dx = p2->x - sx;
		int dy = p2->y - sy;
		if (abs(dx) < 28 && dy > -14 && dy < 44)
		{
			dodge_x += (dx >= 0) ? 4 : -4;
			if (dy < 16)
				dodge_y += 2;
		}
	}

	/* Dodge very close enemy bodies */
	for (int i = 0; i < 100; i++)
	{
		if (enemyAvail[i] != 0)
			continue;
		int dx = p2->x - enemy[i].ex;
		int dy = p2->y - enemy[i].ey;
		if (abs(dx) < 24 && abs(dy) < 24)
		{
			dodge_x += (dx >= 0) ? 4 : -4;
			dodge_y += (dy >= 0) ? 3 : -3;
		}
	}

	*mouseXC = (JE_integer)(clamp_int(vx + dodge_x, -5, 5) * 4);
	*mouseYC = (JE_integer)(clamp_int(vy + dodge_y, -4, 4) * 4);

	/* Keep inside safe playfield bounds */
	if (p2->x + (*mouseXC / 4) < 44)  *mouseXC = (44 - p2->x) * 4;
	if (p2->x + (*mouseXC / 4) > 252) *mouseXC = (252 - p2->x) * 4;
	if (p2->y + (*mouseYC / 4) < 36)  *mouseYC = (36 - p2->y) * 4;
	if (p2->y + (*mouseYC / 4) > 158) *mouseYC = (158 - p2->y) * 4;

	/* Fire whenever enemies are on screen */
	button[0] = any_enemy;
}
