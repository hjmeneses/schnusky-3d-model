/*
 * Textura de un archivo de imagen, leída en otro hilo y con sus versiones reducidas (mipmaps).
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <obs-module.h>
#include <util/threading.h>

#define MAP_MAX_LEVELS 16 // alcanza para 16384 px

struct map_texture {
	char *wanted;  // el archivo pedido
	char *current; // el que está leyendo el hilo o ya está cargado
	pthread_t thread;
	bool running;
	volatile bool done;

	// Lo que deja el hilo. Se conserva: así la textura vuelve al instante si se soltó
	uint8_t *pixels[MAP_MAX_LEVELS];
	uint32_t levels, width, height;
	enum gs_color_format format;

	gs_texture_t *texture;
	bool fresh; // hay imagen nueva sin subir a la tarjeta
};

void map_texture_request(struct map_texture *map, const char *path);
// Una vez por cuadro: arranca o recoge el hilo. Devuelve true si hay imagen nueva (o si falló)
bool map_texture_poll(struct map_texture *map);
// Dentro del contexto de gráficos. Mientras carga la nueva sigue saliendo la anterior
gs_texture_t *map_texture_get(struct map_texture *map);
// Suelta la memoria de video, también dentro del contexto de gráficos; el siguiente get la recupera
void map_texture_release(struct map_texture *map);
void map_texture_free(struct map_texture *map);
