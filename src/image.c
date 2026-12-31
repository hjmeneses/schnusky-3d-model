/*
 * Imagen con sus versiones reducidas (mipmaps). SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Se hacen aquí y no en la tarjeta de video para promediar los colores en luz lineal, y para hacerlo en
 * el hilo de carga.
 */
#include "image.h"

#include <math.h>

#define ENCODE_STEPS 4096

struct srgb_tables {
	float to_linear[256];
	uint8_t from_linear[ENCODE_STEPS + 1];
};

static void fill_tables(struct srgb_tables *t, enum image_kind kind)
{
	const bool color = kind == IMAGE_COLOR;
	for (int i = 0; i < 256; i++) {
		const double c = i / 255.0;
		t->to_linear[i] = (float)(!color ? c : c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
	}
	for (int i = 0; i <= ENCODE_STEPS; i++) {
		const double c = (double)i / ENCODE_STEPS;
		const double s = !color ? c : c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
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
	while (p < IMAGE_MAX_SIDE && (double)n / p > 1.41421356)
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

void image_build(struct image *image, const uint8_t *pixels, uint32_t width, uint32_t height,
		 enum gs_color_format format, enum image_kind kind, uint32_t max_side)
{
	struct srgb_tables *tables = bmalloc(sizeof(*tables));
	fill_tables(tables, kind);

	uint32_t w = nearest_power(width), h = nearest_power(height);
	uint8_t *level = w == width && h == height ? bmemdup(pixels, (size_t)w * h * 4)
						   : resize(tables, pixels, width, height, w, h);
	image->format = format;
	image->levels = 0;
	for (;;) {
		if (w <= max_side && h <= max_side) {
			if (image->levels == 0) {
				image->width = w;
				image->height = h;
			}
			image->pixels[image->levels++] = level;
		}
		if ((w == 1 && h == 1) || image->levels == IMAGE_MAX_LEVELS)
			break;
		const uint32_t nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
		uint8_t *next = halve(tables, level, w, h, nw, nh);
		if (image->levels == 0)
			bfree(level);
		level = next;
		w = nw;
		h = nh;
	}
	bfree(tables);
}

size_t image_bytes(const struct image *image)
{
	return (size_t)image->width * image->height * 4 / 3 * 4;
}

gs_texture_t *image_upload(const struct image *image)
{
	return gs_texture_create(image->width, image->height, image->format, image->levels,
				 (const uint8_t **)image->pixels, 0);
}

void image_free(struct image *image)
{
	for (uint32_t i = 0; i < image->levels; i++)
		bfree(image->pixels[i]);
	image->levels = 0;
}
