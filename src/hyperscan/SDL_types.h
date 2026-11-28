#ifndef HS_SDL_TYPES_H
#define HS_SDL_TYPES_H

#include <stdint.h>
#include <stddef.h>

typedef uint8_t  Uint8;
typedef int8_t   Sint8;
typedef uint16_t Uint16;
typedef int16_t  Sint16;
typedef uint32_t Uint32;
typedef int32_t  Sint32;
typedef uint64_t Uint64;
typedef int64_t  Sint64;

typedef enum
{
	SDL_FALSE = 0,
	SDL_TRUE  = 1
} SDL_bool;

#endif /* HS_SDL_TYPES_H */
