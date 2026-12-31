/*
 * El mapa del globo: un archivo de imagen que se lee en otro hilo. SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "image.h"
#include "loader.h"

struct map_texture {
	struct loader loader;
	struct image *image; // se conserva: así la textura vuelve al instante si se soltó
	gs_texture_t *texture;
	bool fresh; // hay imagen nueva sin subir a la tarjeta
};

void map_texture_init(struct map_texture *map);
void map_texture_request(struct map_texture *map, const char *path); // NULL = ninguno
// Una vez por cuadro. Devuelve true si hay imagen nueva (o si falló)
bool map_texture_poll(struct map_texture *map);
// Dentro del contexto de gráficos. Mientras carga la nueva sigue saliendo la anterior
gs_texture_t *map_texture_get(struct map_texture *map);
// Suelta la memoria de video, también dentro del contexto de gráficos; el siguiente get la recupera
void map_texture_release(struct map_texture *map);
void map_texture_free(struct map_texture *map);
