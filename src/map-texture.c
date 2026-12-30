/*
 * Textura de un archivo de imagen con mipmaps. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Las versiones reducidas se hacen aquí y no en la tarjeta de video: en luz lineal, para que el mapa no
 * se oscurezca al alejarse, y en el hilo de carga, para no detener el video.
 */
#include "map-texture.h"

#include <plugin-support.h>
#include <util/platform.h>

#include <math.h>

#define MAX_SIDE 16384
#define ENCODE_STEPS 4096

struct srgb_tables {
	float to_linear[256];
	uint8_t from_linear[ENCODE_STEPS + 1];
};

static void fill_tables(struct srgb_tables *t)
{
	for (int i = 0; i < 256; i++) {
		const double c = i / 255.0;
		t->to_linear[i] = (float)(c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
	}
	for (int i = 0; i <= ENCODE_STEPS; i++) {
		const double c = (double)i / ENCODE_STEPS;
		const double s = c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
		t->from_linear[i] = (uint8_t)(s * 255.0 + 0.5);
	}
}

static uint8_t *halve(const struct srgb_tables *t, const uint8_t *src, uint32_t w, uint32_t h, uint32_t nw, uint32_t nh)
{
	uint8_t *dst = bmalloc((size_t)nw * nh * 4), *out = dst;
	for (uint32_t y = 0; y < nh; y++) {
		const uint8_t *r0 = src + (size_t)w * 4 * (y * 2);
		const uint8_t *r1 = y * 2 + 1 < h ? r0 + (size_t)w * 4 : r0;
		for (uint32_t x = 0; x < nw; x++) {
			const size_t a = (size_t)x * 8, b = x * 2 + 1 < w ? a + 4 : a;
			for (int c = 0; c < 3; c++) {
				const float sum = t->to_linear[r0[a + c]] + t->to_linear[r0[b + c]] +
						  t->to_linear[r1[a + c]] + t->to_linear[r1[b + c]];
				*out++ = t->from_linear[(int)(sum * 0.25f * ENCODE_STEPS + 0.5f)];
			}
			*out++ = (uint8_t)((r0[a + 3] + r0[b + 3] + r1[a + 3] + r1[b + 3] + 2) / 4);
		}
	}
	return dst;
}

/* libobs no acepta mipmaps en texturas que no midan potencias de dos */
static uint32_t nearest_power(uint32_t n)
{
	uint32_t p = 1;
	while (p < MAX_SIDE && (double)n / p > 1.41421356)
		p *= 2;
	return p;
}

static uint8_t *resize(const struct srgb_tables *t, const uint8_t *src, uint32_t w, uint32_t h, uint32_t nw,
		       uint32_t nh)
{
	uint8_t *dst = bmalloc((size_t)nw * nh * 4), *out = dst;
	for (uint32_t y = 0; y < nh; y++) {
		const float fy = fmaxf(((float)y + 0.5f) * (float)h / (float)nh - 0.5f, 0.0f);
		const uint32_t y0 = (uint32_t)fy, y1 = y0 + 1 < h ? y0 + 1 : y0;
		const float ky = fy - (float)y0;
		const uint8_t *r0 = src + (size_t)w * 4 * y0, *r1 = src + (size_t)w * 4 * y1;
		for (uint32_t x = 0; x < nw; x++) {
			const float fx = fmaxf(((float)x + 0.5f) * (float)w / (float)nw - 0.5f, 0.0f);
			const uint32_t x0 = (uint32_t)fx, x1 = x0 + 1 < w ? x0 + 1 : x0;
			const float kx = fx - (float)x0;
			const float k[4] = {(1.0f - kx) * (1.0f - ky), kx * (1.0f - ky), (1.0f - kx) * ky, kx * ky};
			const uint8_t *p[4] = {r0 + x0 * 4, r0 + x1 * 4, r1 + x0 * 4, r1 + x1 * 4};
			for (int c = 0; c < 3; c++) {
				float sum = 0.0f;
				for (int i = 0; i < 4; i++)
					sum += t->to_linear[p[i][c]] * k[i];
				*out++ = t->from_linear[(int)(sum * ENCODE_STEPS + 0.5f)];
			}
			float alpha = 0.0f;
			for (int i = 0; i < 4; i++)
				alpha += p[i][3] * k[i];
			*out++ = (uint8_t)(alpha + 0.5f);
		}
	}
	return dst;
}

static void drop_pixels(struct map_texture *map)
{
	for (uint32_t i = 0; i < map->levels; i++)
		bfree(map->pixels[i]);
	map->levels = 0;
}

static void *load_thread(void *data)
{
	struct map_texture *map = data;
	os_set_thread_name("schnusky-3d-model: textura");

	uint8_t *first = gs_create_texture_file_data(map->current, &map->format, &map->width, &map->height);
	const bool usable = first && (map->format == GS_RGBA || map->format == GS_BGRA || map->format == GS_BGRX) &&
			    map->width <= MAX_SIDE && map->height <= MAX_SIDE;
	if (usable) {
		struct srgb_tables *tables = bmalloc(sizeof(*tables));
		fill_tables(tables);
		uint32_t w = nearest_power(map->width), h = nearest_power(map->height);
		if (w != map->width || h != map->height) {
			uint8_t *resized = resize(tables, first, map->width, map->height, w, h);
			bfree(first);
			first = resized;
			map->width = w;
			map->height = h;
		}
		map->pixels[0] = first;
		map->levels = 1;
		while ((w > 1 || h > 1) && map->levels < MAP_MAX_LEVELS) {
			const uint32_t nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
			map->pixels[map->levels] = halve(tables, map->pixels[map->levels - 1], w, h, nw, nh);
			map->levels++;
			w = nw;
			h = nh;
		}
		bfree(tables);
	} else {
		bfree(first);
	}
	os_atomic_set_bool(&map->done, true);
	return NULL;
}

void map_texture_request(struct map_texture *map, const char *path)
{
	if (map->wanted && strcmp(map->wanted, path) == 0)
		return;
	bfree(map->wanted);
	map->wanted = bstrdup(path);
}

bool map_texture_poll(struct map_texture *map)
{
	if (map->running) {
		if (!os_atomic_load_bool(&map->done))
			return false;
		pthread_join(map->thread, NULL);
		map->running = false;
		map->fresh = true;
		if (!map->levels)
			obs_log(LOG_WARNING, "could not read image '%s'", map->current);
		return true;
	}
	if (!map->wanted || (map->current && strcmp(map->current, map->wanted) == 0))
		return false;

	drop_pixels(map);
	bfree(map->current);
	map->current = bstrdup(map->wanted);
	os_atomic_set_bool(&map->done, false);
	map->running = pthread_create(&map->thread, NULL, load_thread, map) == 0;
	return false;
}

gs_texture_t *map_texture_get(struct map_texture *map)
{
	if (map->running || (map->texture && !map->fresh))
		return map->texture;

	map_texture_release(map);
	if (map->levels)
		map->texture = gs_texture_create(map->width, map->height, map->format, map->levels,
						 (const uint8_t **)map->pixels, 0);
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
	if (map->running)
		pthread_join(map->thread, NULL);
	drop_pixels(map);
	gs_texture_destroy(map->texture);
	bfree(map->wanted);
	bfree(map->current);
	memset(map, 0, sizeof(*map));
}
