#ifndef HS_RAMCACHE_H
#define HS_RAMCACHE_H

#include <stdint.h>

/* Transparent SDRAM asset cache + background menu preloader.
 * Caches read-only game assets (both CD ISO9660 and USB test builds) in free
 * SDRAM so gameplay NEVER stalls on USB/CD reads during Bosses, Secret Levels,
 * music changes, or mid-level sprite sheet loads. */

void hs_ramcache_init(void);

/* Queue all hot gameplay assets for the selected episode (1..5) for background
 * preloading while the player navigates menus. Safe to call repeatedly. */
void hs_ramcache_queue_episode(unsigned int episode_num);

/* Preload one specific asset synchronously (e.g. music.mus during boot). */
void hs_ramcache_preload_file(const char *name);

/* Incremental non-blocking preload step called from menu event polling:
 * reads one small chunk during the safe post-audio-ISR window so menus stay
 * responsive and audio never glitches. */
void hs_ramcache_bg_tick(void);

/* Finish caching any remaining queued files for the active episode right before
 * mission gameplay starts, then resync DAC audio phase once. */
void hs_ramcache_finish_queue(void);

/* File-handle API used by hs_syscalls.c for read-only game assets. */
int      hs_ramcache_open(const char *name);
int      hs_ramcache_close(int handle);
int      hs_ramcache_read(int handle, void *dst, uint32_t len);
long     hs_ramcache_lseek(int handle, long offset, int whence);
uint32_t hs_ramcache_size(int handle);

#endif /* HS_RAMCACHE_H */
