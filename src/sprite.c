/* 
 * OpenTyrian: A modern cross-platform port of Tyrian
 * Copyright (C) The OpenTyrian Development Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */
#include "sprite.h"

#include "file.h"
#include "logging.h"
#include "opentyr.h"
#include "video.h"

#include <assert.h>
#include <ctype.h>
#include <stdlib.h>

Sprite_array sprite_table[SPRITE_TABLES_MAX];

Sprite2_array shopSpriteSheet;

Sprite2_array explosionSpriteSheet;

Sprite2_array enemySpriteSheets[4];
Uint8 enemySpriteSheetIds[4];

Sprite2_array destructSpriteSheet;

Sprite2_array spriteSheet8;
Sprite2_array spriteSheet9;
Sprite2_array spriteSheet10;
Sprite2_array spriteSheet11;
Sprite2_array spriteSheet12;
Sprite2_array spriteSheetT2k;

void load_sprites_file(unsigned int table, const char *filename)
{
	free_sprites(table);

	File file = dataFileOpen(filename, "rb");
	if (file.error)
	{
		logFatal("Failed to open file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	load_sprites(table, &file);

	if (file.error)
	{
		logFatal("Failed to read from file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	fileClose(&file);
}

void load_sprites(unsigned int table, File *file)
{
	free_sprites(table);
	
	Uint16 count = fileReadU16(file);
	assert(count <= SPRITES_PER_TABLE_MAX);
	count = MIN(count, SPRITES_PER_TABLE_MAX);
	
	sprite_table[table].count = count;
	
	for (size_t i = 0; i < sprite_table[table].count; ++i)
	{
		Sprite *sprite_ = sprite(table, i);

		bool populated = fileReadBool(file);
		if (!populated)
		{
			sprite_->width  = 0;
			sprite_->height = 0;
			sprite_->size   = 0;
			sprite_->data   = NULL;
		}
		else
		{
			sprite_->width  = fileReadU16(file);
			sprite_->height = fileReadU16(file);
			sprite_->size   = fileReadU16(file);
			sprite_->data   = malloc(sprite_->size);
			fileReadExactly(file, sprite_->data, sprite_->size);
		}
	}
}

void free_sprites(unsigned int table)
{
	for (unsigned int i = 0; i < sprite_table[table].count; ++i)
	{
		Sprite * const cur_sprite = sprite(table, i);
		
		cur_sprite->width  = 0;
		cur_sprite->height = 0;
		cur_sprite->size   = 0;
		
		free(cur_sprite->data);
		cur_sprite->data = NULL;
	}
	
	sprite_table[table].count = 0;
}

// does not clip on left or right edges of surface
void blit_sprite(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
				*pixels = *data;
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite_blend(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
				*pixels = (*data & 0xf0) | (((*pixels & 0x0f) + (*data & 0x0f)) / 2);
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

// does not clip on left or right edges of surface
// unsafe because it doesn't check that value won't overflow into hue
// we can replace it when we know that we don't rely on that 'feature'
void blit_sprite_hv_unsafe(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index, Uint8 hue, Sint8 value)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	hue <<= 4;
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
				*pixels = hue | ((*data & 0x0f) + value);
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite_hv(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index, Uint8 hue, Sint8 value)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	hue <<= 4;
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
			{
				Uint8 temp_value = (*data & 0x0f) + value;
				if (temp_value > 0xf)
					temp_value = (temp_value >= 0x1f) ? 0x0 : 0xf;
				
				*pixels = hue | temp_value;
			}
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite_hv_blend(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index, Uint8 hue, Sint8 value)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	hue <<= 4;
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
			{
				Uint8 temp_value = (*data & 0x0f) + value;
				if (temp_value > 0xf)
					temp_value = (temp_value >= 0x1f) ? 0x0 : 0xf;
				
				*pixels = hue | (((*pixels & 0x0f) + temp_value) / 2);
			}
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite_dark(SDL_Surface *surface, int x, int y, unsigned int table, unsigned int index, bool black)
{
	if (index >= sprite_table[table].count || !sprite_exists(table, index))
	{
		assert(false);
		return;
	}
	
	const Sprite * const cur_sprite = sprite(table, index);
	
	const Uint8 *data = cur_sprite->data;
	const Uint8 * const data_ul = data + cur_sprite->size;
	
	const unsigned int width = cur_sprite->width;
	unsigned int x_offset = 0;
	
	assert(surface->format->BitsPerPixel == 8);
	Uint8 *             pixels =    (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (; data < data_ul; ++data)
	{
		switch (*data)
		{
		case 255:  // transparent pixels
			data++;  // next byte tells how many
			pixels += *data;
			x_offset += *data;
			break;
			
		case 254:  // next pixel row
			pixels += width - x_offset;
			x_offset = width;
			break;
			
		case 253:  // 1 transparent pixel
			pixels++;
			x_offset++;
			break;
			
		default:  // set a pixel
			if (pixels >= pixels_ul)
				return;
			if (pixels >= pixels_ll)
				*pixels = black ? 0x00 : ((*pixels & 0xf0) | ((*pixels & 0x0f) / 2));
			
			pixels++;
			x_offset++;
			break;
		}
		if (x_offset >= width)
		{
			pixels += surface->pitch - x_offset;
			x_offset = 0;
		}
	}
}

void JE_loadCompShapes(Sprite2_array *sprite2s, char s)
{
	free_sprite2s(sprite2s);

	char filename[11];
	snprintf(filename, sizeof filename, "newsh%c.shp", tolower(s));
	
	File file = dataFileOpen(filename, "rb");
	if (file.error)
	{
		logFatal("Failed to open file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	sprite2s->size = fileGetLength(&file);
	
	JE_loadCompShapesB(sprite2s, &file);

	if (file.error)
	{
		logFatal("Failed to read from file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	fileClose(&file);
}

void JE_loadCompShapesB(Sprite2_array *sprite2s, File *file)
{
	assert(sprite2s->data == NULL);

	sprite2s->data = malloc(sprite2s->size);
	fileReadExactly(file, sprite2s->data, sprite2s->size);
}

void free_sprite2s(Sprite2_array *sprite2s)
{
	free(sprite2s->data);
	sprite2s->data = NULL;

	sprite2s->size = 0;
}

// does not clip on left or right edges of surface
void blit_sprite2(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	assert(surface->format->BitsPerPixel == 8);
	const int row_step = surface->pitch - 12;
	Uint8 *pixels = (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	if ((unsigned int)y <= (unsigned int)(surface->h - 14) &&
	    (unsigned int)x <= (unsigned int)(surface->pitch - 12))
	{
		for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
		{
			pixels += cmd & 0x0f;
			unsigned int count = cmd >> 4;
			if (count == 0)
			{
				pixels += row_step;
			}
			else
			{
				do
				{
					*pixels++ = *++data;
				} while (--count);
			}
		}
		return;
	}

	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
	{
		pixels += cmd & 0x0f;               // second nibble: transparent pixel count
		unsigned int count = cmd >> 4;      // first nibble: opaque pixel count
		
		if (count == 0) // move to next pixel row
		{
			pixels += row_step;
		}
		else
		{
			while (count--)
			{
				++data;
				
				if (pixels >= pixels_ul)
					return;
				if (pixels >= pixels_ll)
					*pixels = *data;
				
				++pixels;
			}
		}
	}
}

void blit_sprite2_clip(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	assert(surface->format->BitsPerPixel == 8);

	if ((unsigned int)y <= (unsigned int)(surface->h - 14) &&
	    (unsigned int)x <= (unsigned int)(surface->pitch - 12))
	{
		blit_sprite2(surface, x, y, sprite2s, index);
		return;
	}

	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	for (; *data != 0x0f; ++data)
	{
		if (y >= surface->h)
			return;

		Uint8 skip_count = *data & 0x0f;
		Uint8 fill_count = (*data >> 4) & 0x0f;

		x += skip_count;

		if (fill_count == 0) // move to next pixel row
		{
			y += 1;
			x -= 12;
		}
		else if (y >= 0)
		{
			Uint8 *const pixel_row = (Uint8 *)surface->pixels + (y * surface->pitch);
			do
			{
				++data;

				if (x >= 0 && x < surface->pitch)
					pixel_row[x] = *data;
				x += 1;
			} while (--fill_count);
		}
		else
		{
			data += fill_count;
			x += fill_count;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite2_blend(SDL_Surface *surface,  int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	assert(surface->format->BitsPerPixel == 8);
	const int row_step = surface->pitch - 12;
	Uint8 *pixels = (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	if ((unsigned int)y <= (unsigned int)(surface->h - 14) &&
	    (unsigned int)x <= (unsigned int)(surface->pitch - 12))
	{
		for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
		{
			pixels += cmd & 0x0f;
			unsigned int count = cmd >> 4;
			if (count == 0)
			{
				pixels += row_step;
			}
			else
			{
				do
				{
					Uint8 s = *++data;
					Uint8 d = *pixels;
					*pixels++ = (Uint8)((((s & 0x0fu) + (d & 0x0fu)) >> 1) | (s & 0xf0u));
				} while (--count);
			}
		}
		return;
	}

	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
	{
		pixels += cmd & 0x0f;               // second nibble: transparent pixel count
		unsigned int count = cmd >> 4;      // first nibble: opaque pixel count
		
		if (count == 0) // move to next pixel row
		{
			pixels += row_step;
		}
		else
		{
			while (count--)
			{
				++data;
				
				if (pixels >= pixels_ul)
					return;
				if (pixels >= pixels_ll)
				{
					Uint8 s = *data;
					Uint8 d = *pixels;
					*pixels = (Uint8)((((s & 0x0fu) + (d & 0x0fu)) >> 1) | (s & 0xf0u));
				}
				
				++pixels;
			}
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite2_darken(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	assert(surface->format->BitsPerPixel == 8);
	const int row_step = surface->pitch - 12;
	Uint8 *pixels = (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	if ((unsigned int)y <= (unsigned int)(surface->h - 14) &&
	    (unsigned int)x <= (unsigned int)(surface->pitch - 12))
	{
		for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
		{
			pixels += cmd & 0x0f;
			unsigned int count = cmd >> 4;
			if (count == 0)
			{
				pixels += row_step;
			}
			else
			{
				data += count;
				do
				{
					Uint8 d = *pixels;
					*pixels++ = (Uint8)((d & 0xf0u) | ((d & 0x0fu) >> 1));
				} while (--count);
			}
		}
		return;
	}

	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
	{
		pixels += cmd & 0x0f;               // second nibble: transparent pixel count
		unsigned int count = cmd >> 4;      // first nibble: opaque pixel count
		
		if (count == 0) // move to next pixel row
		{
			pixels += row_step;
		}
		else
		{
			while (count--)
			{
				++data;
				
				if (pixels >= pixels_ul)
					return;
				if (pixels >= pixels_ll)
				{
					Uint8 d = *pixels;
					*pixels = (Uint8)((d & 0xf0u) | ((d & 0x0fu) >> 1));
				}
				
				++pixels;
			}
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite2_filter(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index, Uint8 filter)
{
	assert(surface->format->BitsPerPixel == 8);
	const int row_step = surface->pitch - 12;
	Uint8 *pixels = (Uint8 *)surface->pixels + (y * surface->pitch) + x;
	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	if ((unsigned int)y <= (unsigned int)(surface->h - 14) &&
	    (unsigned int)x <= (unsigned int)(surface->pitch - 12))
	{
		for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
		{
			pixels += cmd & 0x0f;
			unsigned int count = cmd >> 4;
			if (count == 0)
			{
				pixels += row_step;
			}
			else
			{
				do
				{
					*pixels++ = (Uint8)(filter | (*++data & 0x0fu));
				} while (--count);
			}
		}
		return;
	}

	const Uint8 * const pixels_ll = (Uint8 *)surface->pixels,  // lower limit
	            * const pixels_ul = (Uint8 *)surface->pixels + (surface->h * surface->pitch);  // upper limit
	
	for (Uint8 cmd; (cmd = *data) != 0x0f; ++data)
	{
		pixels += cmd & 0x0f;               // second nibble: transparent pixel count
		unsigned int count = cmd >> 4;      // first nibble: opaque pixel count
		
		if (count == 0) // move to next pixel row
		{
			pixels += row_step;
		}
		else
		{
			while (count--)
			{
				++data;
				
				if (pixels >= pixels_ul)
					return;
				if (pixels >= pixels_ll)
					*pixels = filter | (*data & 0x0f);
				
				++pixels;
			}
		}
	}
}

void blit_sprite2_filter_clip(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index, Uint8 filter)
{
	assert(surface->format->BitsPerPixel == 8);

	const Uint8 *data = sprite2s.data + SDL_SwapLE16(((Uint16 *)sprite2s.data)[index - 1]);

	for (; *data != 0x0f; ++data)
	{
		if (y >= surface->h)
			return;

		Uint8 skip_count = *data & 0x0f;
		Uint8 fill_count = (*data >> 4) & 0x0f;

		x += skip_count;

		if (fill_count == 0) // move to next pixel row
		{
			y += 1;
			x -= 12;
		}
		else if (y >= 0)
		{
			Uint8 *const pixel_row = (Uint8 *)surface->pixels + (y * surface->pitch);
			do
			{
				++data;

				if (x >= 0 && x < surface->pitch)
					pixel_row[x] = filter | (*data & 0x0f);;
				x += 1;
			} while (--fill_count);
		}
		else
		{
			data += fill_count;
			x += fill_count;
		}
	}
}

// does not clip on left or right edges of surface
void blit_sprite2x2(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	blit_sprite2(surface, x,      y,      sprite2s, index);
	blit_sprite2(surface, x + 12, y,      sprite2s, index + 1);
	blit_sprite2(surface, x,      y + 14, sprite2s, index + 19);
	blit_sprite2(surface, x + 12, y + 14, sprite2s, index + 20);
}

void blit_sprite2x2_clip(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	blit_sprite2_clip(surface, x,      y,      sprite2s, index);
	blit_sprite2_clip(surface, x + 12, y,      sprite2s, index + 1);
	blit_sprite2_clip(surface, x,      y + 14, sprite2s, index + 19);
	blit_sprite2_clip(surface, x + 12, y + 14, sprite2s, index + 20);
}

// does not clip on left or right edges of surface
void blit_sprite2x2_blend(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	blit_sprite2_blend(surface, x,      y,      sprite2s, index);
	blit_sprite2_blend(surface, x + 12, y,      sprite2s, index + 1);
	blit_sprite2_blend(surface, x,      y + 14, sprite2s, index + 19);
	blit_sprite2_blend(surface, x + 12, y + 14, sprite2s, index + 20);
}

// does not clip on left or right edges of surface
void blit_sprite2x2_darken(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index)
{
	blit_sprite2_darken(surface, x,      y,      sprite2s, index);
	blit_sprite2_darken(surface, x + 12, y,      sprite2s, index + 1);
	blit_sprite2_darken(surface, x,      y + 14, sprite2s, index + 19);
	blit_sprite2_darken(surface, x + 12, y + 14, sprite2s, index + 20);
}

// does not clip on left or right edges of surface
void blit_sprite2x2_filter(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index, Uint8 filter)
{
	blit_sprite2_filter(surface, x,      y,      sprite2s, index, filter);
	blit_sprite2_filter(surface, x + 12, y,      sprite2s, index + 1, filter);
	blit_sprite2_filter(surface, x,      y + 14, sprite2s, index + 19, filter);
	blit_sprite2_filter(surface, x + 12, y + 14, sprite2s, index + 20, filter);
}

void blit_sprite2x2_filter_clip(SDL_Surface *surface, int x, int y, Sprite2_array sprite2s, unsigned int index, Uint8 filter)
{
	blit_sprite2_filter_clip(surface, x,      y,      sprite2s, index, filter);
	blit_sprite2_filter_clip(surface, x + 12, y,      sprite2s, index + 1, filter);
	blit_sprite2_filter_clip(surface, x,      y + 14, sprite2s, index + 19, filter);
	blit_sprite2_filter_clip(surface, x + 12, y + 14, sprite2s, index + 20, filter);
}

static bool decode_sprite2_tile(const Sprite2_array *sheet, unsigned int index,
                                Uint8 grid[14][12], bool opaque[14][12])
{
	memset(grid, 0, 14 * 12);
	memset(opaque, 0, 14 * 12);

	if (sheet->data == NULL || index == 0)
		return false;

	size_t off_pos = (size_t)(index - 1) * 2;
	if (off_pos + 1 >= sheet->size)
		return false;

	size_t pos = (size_t)sheet->data[off_pos] | ((size_t)sheet->data[off_pos + 1] << 8);
	int x = 0, y = 0;

	while (pos < sheet->size)
	{
		Uint8 b = sheet->data[pos];
		if (b == 0x0f)
			return true;

		int skip = b & 0x0f;
		int count = (b >> 4) & 0x0f;
		x += skip;

		if (count == 0)
		{
			y += 1;
			x -= 12;
		}
		else
		{
			while (count--)
			{
				++pos;
				if (pos >= sheet->size)
					return false;
				if (y >= 0 && y < 14 && x >= 0 && x < 12)
				{
					grid[y][x] = sheet->data[pos];
					opaque[y][x] = true;
				}
				++x;
			}
		}
		++pos;
	}

	return true;
}

static bool decode_sprite2x2_grid(const Sprite2_array *sheet, unsigned int base_index,
                                  Uint8 grid[28][24], bool opaque[28][24])
{
	const unsigned int tile_idx[4] = { base_index, base_index + 1, base_index + 19, base_index + 20 };
	const int tile_ox[4] = { 0, 12, 0, 12 };
	const int tile_oy[4] = { 0, 0, 14, 14 };

	for (int t = 0; t < 4; ++t)
	{
		Uint8 tg[14][12];
		bool to[14][12];
		if (!decode_sprite2_tile(sheet, tile_idx[t], tg, to))
			return false;

		for (int y = 0; y < 14; ++y)
		{
			for (int x = 0; x < 12; ++x)
			{
				grid[tile_oy[t] + y][tile_ox[t] + x] = tg[y][x];
				opaque[tile_oy[t] + y][tile_ox[t] + x] = to[y][x];
			}
		}
	}

	return true;
}

static size_t encode_sprite2_tile(Uint8 grid[14][12], bool opaque[14][12], Uint8 out[320])
{
	size_t len = 0;

	for (int y = 0; y < 14; ++y)
	{
		int cx = 0;
		int x = 0;
		while (x < 12)
		{
			if (!opaque[y][x])
			{
				++x;
				continue;
			}
			int skip = x - cx;
			int start = x;
			while (x < 12 && opaque[y][x])
				++x;
			int fill = x - start;
			out[len++] = (Uint8)(((fill & 0x0f) << 4) | (skip & 0x0f));
			for (int rx = start; rx < x; ++rx)
				out[len++] = grid[y][rx];
			cx = x;
		}
		if (y < 13)
			out[len++] = (Uint8)(12 - cx);
	}
	out[len++] = 0x0f;
	return len;
}

static void replace_sprite2x2_grid(Sprite2_array *sheet, unsigned int base_index,
                                   Uint8 grid[28][24], bool opaque[28][24])
{
	const unsigned int tile_idx[4] = { base_index, base_index + 1, base_index + 19, base_index + 20 };
	const int tile_ox[4] = { 0, 12, 0, 12 };
	const int tile_oy[4] = { 0, 0, 14, 14 };

	Uint8 encoded[4][320];
	size_t enc_len[4];
	size_t total_add = 0;

	for (int t = 0; t < 4; ++t)
	{
		Uint8 tg[14][12];
		bool to[14][12];
		for (int y = 0; y < 14; ++y)
		{
			for (int x = 0; x < 12; ++x)
			{
				tg[y][x] = grid[tile_oy[t] + y][tile_ox[t] + x];
				to[y][x] = opaque[tile_oy[t] + y][tile_ox[t] + x];
			}
		}
		enc_len[t] = encode_sprite2_tile(tg, to, encoded[t]);
		total_add += enc_len[t];
	}

	if (sheet->size + total_add > 65535u)
		return;

	Uint8 *new_data = realloc(sheet->data, sheet->size + total_add);
	if (new_data == NULL)
		return;

	sheet->data = new_data;

	for (int t = 0; t < 4; ++t)
	{
		size_t new_off = sheet->size;
		memcpy(sheet->data + new_off, encoded[t], enc_len[t]);
		sheet->size += enc_len[t];

		size_t off_pos = (size_t)(tile_idx[t] - 1) * 2;
		sheet->data[off_pos]     = (Uint8)(new_off & 0xff);
		sheet->data[off_pos + 1] = (Uint8)((new_off >> 8) & 0xff);
	}
}

static void repair_ship_sprite_tables(void)
{
	Uint8 grid[28][24];
	bool opaque[28][24];

	/* 1. PeteZoomer hard-right banking frame (spriteSheetT2k base 123):
	 *    Original Tyrian 2000 art filled the exterior with opaque 0x40 (black)
	 *    instead of transparent. Keep 0x40 only where 4-adjacent to hull pixels
	 *    to preserve the 1px black outline matching the other four banking frames. */
	if (decode_sprite2x2_grid(&spriteSheetT2k, 123, grid, opaque) &&
	    opaque[0][0] && grid[0][0] == 0x40 &&
	    opaque[0][23] && grid[0][23] == 0x40 &&
	    opaque[27][0] && grid[27][0] == 0x40 &&
	    opaque[27][23] && grid[27][23] == 0x40)
	{
		bool clean_opaque[28][24];
		memcpy(clean_opaque, opaque, sizeof(clean_opaque));

		for (int y = 0; y < 28; ++y)
		{
			for (int x = 0; x < 24; ++x)
			{
				if (opaque[y][x] && grid[y][x] == 0x40)
				{
					bool adj_hull = false;
					const int dy[4] = { -1, 1, 0, 0 };
					const int dx[4] = { 0, 0, -1, 1 };
					for (int d = 0; d < 4; ++d)
					{
						int ny = y + dy[d];
						int nx = x + dx[d];
						if (ny >= 0 && ny < 28 && nx >= 0 && nx < 24 &&
						    opaque[ny][nx] && grid[ny][nx] != 0x40 && grid[ny][nx] != 0x01)
						{
							adj_hull = true;
							break;
						}
					}
					if (!adj_hull)
						clean_opaque[y][x] = false;
				}
			}
		}

		replace_sprite2x2_grid(&spriteSheetT2k, 123, grid, clean_opaque);
	}

	/* 2. Gencore II hard-left banking frame (spriteSheetT2k base 77):
	 *    Original Tyrian 2000 art corrupted its dark 0x30 outline to bright
	 *    white (0xfe) and dropped 8 hull highlight pixels. Replace with the
	 *    exact horizontal mirror of hard-right frame (base 85). */
	Uint8 r_grid[28][24];
	bool r_opaque[28][24];
	if (decode_sprite2x2_grid(&spriteSheetT2k, 77, grid, opaque) &&
	    decode_sprite2x2_grid(&spriteSheetT2k, 85, r_grid, r_opaque))
	{
		int l_white = 0, r_white = 0, r_outline = 0;
		for (int y = 0; y < 28; ++y)
		{
			for (int x = 0; x < 24; ++x)
			{
				if (opaque[y][x] && grid[y][x] == 0xfe)
					++l_white;
				if (r_opaque[y][x] && r_grid[y][x] == 0xfe)
					++r_white;
				if (r_opaque[y][x] && r_grid[y][x] == 0x30)
					++r_outline;
			}
		}
		if (l_white >= 40 && r_white == 0 && r_outline >= 40)
		{
			Uint8 mir_grid[28][24];
			bool mir_opaque[28][24];
			for (int y = 0; y < 28; ++y)
			{
				for (int x = 0; x < 24; ++x)
				{
					mir_grid[y][x] = r_grid[y][23 - x];
					mir_opaque[y][x] = r_opaque[y][23 - x];
				}
			}
			replace_sprite2x2_grid(&spriteSheetT2k, 77, mir_grid, mir_opaque);
		}
	}

	/* 3. Christmas mode SuperCarrot / Christmas Tree (tyrianc.shp spriteSheet9
	 *    bases 115..123): Original art left an opaque 0xb0 dark rectangle around
	 *    all five banking frames (the tree already has its own 0x20 outline). */
	const unsigned int xmas_bases[5] = { 115, 117, 119, 121, 123 };
	for (int f = 0; f < 5; ++f)
	{
		if (decode_sprite2x2_grid(&spriteSheet9, xmas_bases[f], grid, opaque) &&
		    opaque[0][0] && grid[0][0] == 0xb0 &&
		    opaque[0][23] && grid[0][23] == 0xb0 &&
		    opaque[27][0] && grid[27][0] == 0xb0 &&
		    opaque[27][23] && grid[27][23] == 0xb0)
		{
			for (int y = 0; y < 28; ++y)
			{
				for (int x = 0; x < 24; ++x)
				{
					if (opaque[y][x] && grid[y][x] == 0xb0)
						opaque[y][x] = false;
				}
			}
			replace_sprite2x2_grid(&spriteSheet9, xmas_bases[f], grid, opaque);
		}
	}
}

void JE_loadMainShapeTables(const char *filename)
{
	enum { SHP_NUM = 13 };
	
	File file = dataFileOpen(filename, "rb");
	if (file.error)
	{
		logFatal("Failed to open file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	long positions[SHP_NUM + 1];

	Uint16 count = fileReadU16(&file);
	assert(count == SHP_NUM);
	count = MIN(count, SHP_NUM);

	for (size_t i = 0; i < count; ++i)
		positions[i] = fileReadU32(&file);

	long fileLength = fileGetLength(&file);
	for (size_t i = count; i < COUNTOF(positions); ++i)
		positions[i] = fileLength;
	
	size_t i;

	// fonts, interface, option sprites
	for (i = 0; i < 7; i++)
	{
		fileSetPosition(&file, positions[i]);

		load_sprites(i, &file);
	}
	
	// player shot sprites
	spriteSheet8.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheet8, &file);
	i++;
	
	// player ship sprites
	spriteSheet9.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheet9, &file);
	i++;
	
	// power-up sprites
	spriteSheet10.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheet10, &file);
	i++;
	
	// coins, datacubes, etc sprites
	spriteSheet11.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheet11, &file);
	i++;
	
	// more player shot sprites
	spriteSheet12.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheet12, &file);
	i++;

	// Tyrian 2000 ship sprites
	spriteSheetT2k.size = positions[i + 1] - positions[i];
	JE_loadCompShapesB(&spriteSheetT2k, &file);

	if (file.error)
	{
		logFatal("Failed to read from file '%s': %s", filename, fileGetError(&file));
		exit(EXIT_FAILURE);
	}

	fileClose(&file);

	repair_ship_sprite_tables();
}

void free_main_shape_tables(void)
{
	for (uint i = 0; i < COUNTOF(sprite_table); ++i)
		free_sprites(i);
	
	free_sprite2s(&spriteSheet8);
	free_sprite2s(&spriteSheet9);
	free_sprite2s(&spriteSheet10);
	free_sprite2s(&spriteSheet11);
	free_sprite2s(&spriteSheet12);
	free_sprite2s(&spriteSheetT2k);
}
