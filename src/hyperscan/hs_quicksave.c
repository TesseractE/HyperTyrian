#include "hs_quicksave.h"
#include "hs_rfid_xmen.h"
#include "hs_video.h"

#include "backgrnd.h"
#include "config.h"
#include "episodes.h"
#include "lvllib.h"
#include "mainint.h"
#include "nortsong.h"
#include "player.h"
#include "shots.h"
#include "sndmast.h"
#include "tyrian2.h"
#include "varz.h"

#include <stdio.h>
#include <string.h>

#define QS_MAGIC 0x48545153u /* "HTQS" */

typedef struct
{
	uint32_t magic;
	bool     has_mid_level;

	/* Mission & campaign state */
	JE_byte     episodeNum;
	JE_byte     initial_episode_num;
	JE_byte     mainLevel;
	JE_byte     nextLevel;
	JE_byte     saveLevel;
	JE_shortint difficultyLevel;
	JE_shortint initialDifficulty;
	JE_boolean  gameHasRepeated;
	JE_byte     secretHint;
	JE_word     cubeMax;
	JE_word     cubeList[4];
	char        levelName[11];
	char        lastLevelName[11];

	/* Full player structs (cash, items, armor, shield, pos, sidekicks) */
	Player      player[2];
	uint        power;
	uint        lastPower;
	uint        powerAdd;

	/* Active run's X-Men RFID shop unlocks & card session uses */
	hs_rfid_state_t rfid_state;

	/* Mid-level live snapshot (restored directly when quickloading in same level) */
	JE_word     curLoc;
	JE_word     eventLoc;
	JE_integer  mapX, mapY, mapY2, mapY3;
	JE_byte   **mapYPos, **mapY2Pos, **mapY3Pos;
	JE_boolean  levelTimer;
	JE_word     levelTimerCountdown;
	JE_MultiEnemyType enemy;
	JE_byte     enemyAvail[100];
	JE_word     boss_bar[2];
	JE_byte     shotAvail[MAX_PWEAPON];
	PlayerShotDataType playerShotData[MAX_PWEAPON + 1];
} hs_quicksave_t;

static hs_quicksave_t s_qs;

bool hs_quicksave_has_data(void)
{
	return s_qs.magic == QS_MAGIC;
}

void hs_quicksave_save(bool mid_level)
{
	s_qs.magic               = QS_MAGIC;
	s_qs.has_mid_level       = mid_level;
	s_qs.episodeNum          = episodeNum;
	s_qs.initial_episode_num = initial_episode_num;
	s_qs.mainLevel           = mainLevel;
	s_qs.nextLevel           = nextLevel;
	s_qs.saveLevel           = saveLevel;
	s_qs.difficultyLevel     = difficultyLevel;
	s_qs.initialDifficulty   = initialDifficulty;
	s_qs.gameHasRepeated     = gameHasRepeated;
	s_qs.secretHint          = secretHint;
	s_qs.cubeMax             = cubeMax;
	memcpy(s_qs.cubeList, cubeList, sizeof(cubeList));
	memcpy(s_qs.levelName, levelName, sizeof(levelName));
	memcpy(s_qs.lastLevelName, lastLevelName, sizeof(lastLevelName));

	memcpy(s_qs.player, player, sizeof(player));
	s_qs.power     = power;
	s_qs.lastPower = lastPower;
	s_qs.powerAdd  = powerAdd;
	hs_rfid_export_state(&s_qs.rfid_state);

	if (mid_level)
	{
		s_qs.curLoc              = curLoc;
		s_qs.eventLoc            = eventLoc;
		s_qs.mapX                = mapX;
		s_qs.mapY                = mapY;
		s_qs.mapY2               = mapY2;
		s_qs.mapY3               = mapY3;
		s_qs.mapYPos             = mapYPos;
		s_qs.mapY2Pos            = mapY2Pos;
		s_qs.mapY3Pos            = mapY3Pos;
		s_qs.levelTimer          = levelTimer;
		s_qs.levelTimerCountdown = levelTimerCountdown;
		memcpy(s_qs.enemy, enemy, sizeof(enemy));
		memcpy(s_qs.enemyAvail, enemyAvail, sizeof(enemyAvail));
		memcpy(s_qs.boss_bar, boss_bar, sizeof(boss_bar));
		memcpy(s_qs.shotAvail, shotAvail, sizeof(shotAvail));
		memcpy(s_qs.playerShotData, playerShotData, sizeof(playerShotData));
	}

	char msg[54];
	snprintf(msg, sizeof(msg), "RAM QUICKSAVE STORED (EP%u %s)",
	         (unsigned)episodeNum, levelName[0] ? levelName : "SHOP");
	hs_video_toast(msg, hs_rgb565(100, 255, 220), 3000);
	JE_playSampleNum(S_POWERUP);
	printf("[QUICKSAVE] Saved in RAM (mid_level=%d ep=%u lvl=%u armor=%u cash=%lu)\n",
	       mid_level ? 1 : 0, (unsigned)episodeNum, (unsigned)mainLevel,
	       (unsigned)player[0].armor, (unsigned long)player[0].cash);
}

bool hs_quicksave_load(bool in_gameplay)
{
	if (s_qs.magic != QS_MAGIC)
	{
		hs_video_toast("NO RAM QUICKSAVE IN MEMORY!", hs_rgb565(255, 140, 140), 2500);
		JE_playSampleNum(S_CLINK);
		return false;
	}

	/* Preserve live `lives` pointer in Player struct */
	Uint8 *lives0 = player[0].lives;
	Uint8 *lives1 = player[1].lives;
	memcpy(player, s_qs.player, sizeof(player));
	player[0].lives = lives0;
	player[1].lives = lives1;

	power     = s_qs.power;
	lastPower = s_qs.lastPower;
	powerAdd  = s_qs.powerAdd;
	hs_rfid_import_state(&s_qs.rfid_state);

	/* Fast exact mid-level restore if we are currently inside the same level! */
	if (in_gameplay && s_qs.has_mid_level &&
	    episodeNum == s_qs.episodeNum && mainLevel == s_qs.mainLevel)
	{
		curLoc              = s_qs.curLoc;
		eventLoc            = s_qs.eventLoc;
		mapX                = s_qs.mapX;
		mapY                = s_qs.mapY;
		mapY2               = s_qs.mapY2;
		mapY3               = s_qs.mapY3;
		mapYPos             = s_qs.mapYPos;
		mapY2Pos            = s_qs.mapY2Pos;
		mapY3Pos            = s_qs.mapY3Pos;
		levelTimer          = s_qs.levelTimer;
		levelTimerCountdown = s_qs.levelTimerCountdown;
		memcpy(enemy, s_qs.enemy, sizeof(enemy));
		memcpy(enemyAvail, s_qs.enemyAvail, sizeof(enemyAvail));
		memcpy(boss_bar, s_qs.boss_bar, sizeof(boss_bar));
		memcpy(shotAvail, s_qs.shotAvail, sizeof(shotAvail));
		memcpy(playerShotData, s_qs.playerShotData, sizeof(playerShotData));

		/* Clear enemy shots & give brief invulnerability window on quickload */
		memset(enemyShotAvail, 1, sizeof(enemyShotAvail));
		player[0].invulnerable_ticks = 45;
		if (twoPlayerMode)
			player[1].invulnerable_ticks = 45;

		hs_video_toast("RAM QUICKLOAD RESTORED!", hs_rgb565(120, 255, 160), 2500);
		JE_playSampleNum(S_ITEM);
		printf("[QUICKSAVE] Mid-level RAM quickload restored (ep=%u lvl=%u armor=%u)\n",
		       (unsigned)episodeNum, (unsigned)mainLevel, (unsigned)player[0].armor);
		return true;
	}

	/* Cross-level / from-shop quickload: restore full mission state directly from SDRAM */
	if (episodeNum != s_qs.episodeNum)
		JE_initEpisode(s_qs.episodeNum);
	initial_episode_num = s_qs.initial_episode_num;
	mainLevel           = s_qs.mainLevel;
	nextLevel           = s_qs.nextLevel;
	saveLevel           = s_qs.saveLevel;
	difficultyLevel     = s_qs.difficultyLevel;
	initialDifficulty   = s_qs.initialDifficulty;
	gameHasRepeated     = s_qs.gameHasRepeated;
	secretHint          = s_qs.secretHint;
	cubeMax             = s_qs.cubeMax;
	memcpy(cubeList, s_qs.cubeList, sizeof(cubeList));
	memcpy(levelName, s_qs.levelName, sizeof(levelName));
	memcpy(lastLevelName, s_qs.lastLevelName, sizeof(lastLevelName));
	gameLoaded = true;
	if (in_gameplay)
		jumpSection = true;

	hs_video_toast("RAM QUICKSAVE LOADED!", hs_rgb565(120, 255, 160), 2500);
	JE_playSampleNum(S_ITEM);
	printf("[QUICKSAVE] Mission RAM quickload restored (ep=%u lvl=%u)\n",
	       (unsigned)episodeNum, (unsigned)saveLevel);
	return true;
}
