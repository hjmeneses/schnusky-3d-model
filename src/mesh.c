/*
 * Mallas para dibujar con libobs. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "mesh.h"

#include <graphics/vec2.h>
#include <graphics/vec3.h>

#include <math.h>

#define PI 3.14159265358979323846

bool mesh_create_globe(struct mesh *mesh, uint32_t columns, uint32_t rows)
{
	const size_t across = (size_t)columns + 1;
	const size_t count = across * (rows + 1);
	struct gs_vb_data *vb = gs_vbdata_create();
	vb->num = count;
	vb->points = bmalloc(sizeof(struct vec3) * count);
	vb->normals = bmalloc(sizeof(struct vec3) * count);
	vb->num_tex = 1;
	vb->tvarray = bzalloc(sizeof(struct gs_tvertarray));
	vb->tvarray[0].width = 2;
	vb->tvarray[0].array = bmalloc(sizeof(struct vec2) * count);
	struct vec2 *uv = vb->tvarray[0].array;

	// La primera y la última columna coinciden en el espacio, pero una lee la orilla
	// izquierda del mapa y la otra la derecha: por eso no se nota la costura
	for (uint32_t r = 0; r <= rows; r++) {
		const double v = (double)r / rows, lat = PI * (0.5 - v);
		for (uint32_t c = 0; c <= columns; c++) {
			const double u = (double)c / columns, lon = 2.0 * PI * (u - 0.5);
			const size_t i = r * across + c;
			vec3_set(&vb->points[i], (float)(cos(lat) * sin(lon)), (float)sin(lat),
				 (float)(cos(lat) * cos(lon)));
			vb->normals[i] = vb->points[i];
			vec2_set(&uv[i], (float)u, (float)v);
		}
	}

	const size_t index_count = (size_t)columns * rows * 6;
	uint32_t *index = bmalloc(sizeof(uint32_t) * index_count), *out = index;
	for (uint32_t r = 0; r < rows; r++) {
		for (uint32_t c = 0; c < columns; c++) {
			const uint32_t a = (uint32_t)(r * across + c), b = (uint32_t)(a + across);
			*out++ = a;
			*out++ = b;
			*out++ = a + 1;
			*out++ = a + 1;
			*out++ = b;
			*out++ = b + 1;
		}
	}

	// libobs se queda con los datos y los libera
	mesh->vertices = gs_vertexbuffer_create(vb, 0);
	mesh->indices = gs_indexbuffer_create(GS_UNSIGNED_LONG, index, index_count, 0);
	if (mesh->vertices && mesh->indices)
		return true;
	mesh_free(mesh);
	return false;
}

void mesh_draw(const struct mesh *mesh)
{
	gs_load_vertexbuffer(mesh->vertices);
	gs_load_indexbuffer(mesh->indices);
	gs_draw(GS_TRIS, 0, 0);
	gs_load_vertexbuffer(NULL);
	gs_load_indexbuffer(NULL);
}

void mesh_free(struct mesh *mesh)
{
	gs_vertexbuffer_destroy(mesh->vertices);
	gs_indexbuffer_destroy(mesh->indices);
	mesh->vertices = NULL;
	mesh->indices = NULL;
}
