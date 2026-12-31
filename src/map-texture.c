/*
 * El mapa del globo. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "map-texture.h"

#include <plugin-support.h>

static void drop_image(void *image)
{
	if (!image)
		return;
	image_free(image);
	bfree(image);
}

static void *load_map(const char *path, const volatile bool *cancel)
{
	UNUSED_PARAMETER(cancel);
	enum gs_color_format format;
	uint32_t width, height;
	uint8_t *pixels = gs_create_texture_file_data(path, &format, &width, &height);
	struct image *image = NULL;
	if (pixels && (format == GS_RGBA || format == GS_BGRA || format == GS_BGRX) && width <= IMAGE_MAX_SIDE &&
	    height <= IMAGE_MAX_SIDE) {
		image = bzalloc(sizeof(*image));
		image_build(image, pixels, width, height, format, IMAGE_COLOR, IMAGE_MAX_SIDE);
	} else {
		obs_log(LOG_WARNING, "could not read image '%s'", path);
	}
	bfree(pixels);
	return image;
}

void map_texture_init(struct map_texture *map)
{
	map->loader.load = load_map;
	map->loader.discard = drop_image;
}

void map_texture_request(struct map_texture *map, const char *path)
{
	loader_request(&map->loader, path);
}

bool map_texture_poll(struct map_texture *map)
{
	void *image;
	if (!loader_poll(&map->loader, &image))
		return false;
	drop_image(map->image);
	map->image = image;
	map->fresh = true;
	return true;
}

gs_texture_t *map_texture_get(struct map_texture *map)
{
	if (map->texture && !map->fresh)
		return map->texture;
	map_texture_release(map);
	if (map->image)
		map->texture = image_upload(map->image);
	map->fresh = false;
	return map->texture;
}

void map_texture_release(struct map_texture *map)
{
	gs_texture_destroy(map->texture);
	map->texture = NULL;
}

void map_texture_free(struct map_texture *map)
{
	loader_free(&map->loader);
	drop_image(map->image);
	map->image = NULL;
	map_texture_release(map);
}
