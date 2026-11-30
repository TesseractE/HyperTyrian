#ifndef HS_RAMCACHE_H
#define HS_RAMCACHE_H

#include <stdint.h>

/* Transparent SDRAM asset cache with clean visual episode preloading.
 * Caches read-only game assets (both CD ISO9660 and USB test builds) in free
 * SDRAM once per episode with audio cleanly paused and a live progress bar so
 * gameplay NEVER stalls on USB/CD reads during Bosses, Secret Levels, music
 * changes, or mid-level sprite sheet loads — and interactive menus NEVER suffer
 * background USB/I2C collisions or audio burbling. */

void hs_ramcache_init(void);

/* Preload one specific asset synchronously (e.g. MUSIC.MUS during boot). */
void hs_ramcache_preload_file(const char *name);

/* Preload all uncached assets for the active episode (1..5) into SDRAM with a
 * live progress bar and cleanly paused/resynced audio. Returns immediately in
 * 0 ms if the episode is already cached (e.g. subsequent missions). */
void hs_ramcache_preload_episode_ui(unsigned int episode_num);

/* File-handle API used by hs_syscalls.c for read-only game assets. */
int      hs_ramcache_open(const char *name);
int      hs_ramcache_close(int handle);
int      hs_ramcache_read(int handle, void *dst, uint32_t len);
long     hs_ramcache_lseek(int handle, long offset, int whence);
uint32_t hs_ramcache_size(int handle);

#endif /* HS_RAMCACHE_H */
