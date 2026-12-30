/*
 * Mallas para dibujar con libobs. SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <obs-module.h>

struct mesh {
	gs_vertbuffer_t *vertices; // posición, normal y coordenadas de textura
	gs_indexbuffer_t *indices;
};

// Esfera de radio 1 con un mapa equirrectangular (360 x 180 grados): la longitud 0 mira a +z,
// el este a +x y el norte a +y. Llamar dentro del contexto de gráficos.
bool mesh_create_globe(struct mesh *mesh, uint32_t columns, uint32_t rows);
void mesh_draw(const struct mesh *mesh);
void mesh_free(struct mesh *mesh);
