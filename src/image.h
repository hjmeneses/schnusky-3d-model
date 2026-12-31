/*
 * Imagen con sus versiones reducidas (mipmaps), lista para subir a la tarjeta de video.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <obs-module.h>

#define IMAGE_MAX_LEVELS 16
#define IMAGE_MAX_SIDE 16384

enum image_kind {
	IMAGE_COLOR, // sRGB: se promedia en luz lineal, para que no se oscurezca al alejarse
	IMAGE_DATA,  // números: normales, rugosidad...
};

struct image {
	uint8_t *pixels[IMAGE_MAX_LEVELS];
	uint32_t levels, width, height;
	enum gs_color_format format;
};

// Copia pixels (4 bytes por pixel) y lo ajusta a potencias de dos de max_side como mucho
void image_build(struct image *image, const uint8_t *pixels, uint32_t width, uint32_t height,
		 enum gs_color_format format, enum image_kind kind, uint32_t max_side);
size_t image_bytes(const struct image *image);
// Dentro del contexto de gráficos
gs_texture_t *image_upload(const struct image *image);
void image_free(struct image *image);
