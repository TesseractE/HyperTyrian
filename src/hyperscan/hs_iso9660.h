#ifndef HS_ISO9660_H
#define HS_ISO9660_H

#include <stdint.h>

int      hs_iso_mount(void);
int      hs_iso_file_count(void);
int      hs_iso_open(const char *path);
int      hs_iso_close(int handle);
int      hs_iso_read(int handle, void *buf, uint32_t len);
long     hs_iso_lseek(int handle, long offset, int whence);
uint32_t hs_iso_size(int handle);
void     hs_iso_release_bios(void);

#endif /* HS_ISO9660_H */
