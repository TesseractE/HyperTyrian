#ifndef HS_CD_H
#define HS_CD_H

#include <stdint.h>

#define HS_CD_SECTOR_SIZE 2048u

int hs_cd_init(void);
int hs_cd_read(uint32_t lba, void *dst, uint32_t count);
void hs_cd_park(void);
uint32_t hs_cd_sectors_read(void);
uint32_t hs_cd_seeks(void);

#endif /* HS_CD_H */
