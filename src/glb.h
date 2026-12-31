/*
 * Modelos .glb (glTF 2.0). SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "image.h"
#include "mesh.h"

#include <util/darray.h>

enum glb_error {
	GLB_OK,
	GLB_UNREADABLE,
	GLB_COMPRESSED, // Draco o meshopt
	GLB_EMPTY,
};

struct glb_part;
struct glb_texture;

struct glb {
	enum glb_error error;
	size_t triangles;
	DARRAY(struct glb_part) parts; // una por material
	DARRAY(struct glb_texture) textures;
	size_t uploaded; // texturas que ya están en la tarjeta
	gs_texture_t *white, *flat;
};

// En cualquier hilo. Junta las piezas por material y acomoda el modelo en una esfera de radio 1.
// Siempre devuelve algo (revisar error), salvo si se cancela
struct glb *glb_load(const char *path, const volatile bool *cancel);
void glb_free(struct glb *glb);

// Lo que sigue, dentro del contexto de gráficos.
// Sube un poco en cada llamada, para no detener el video; devuelve true cuando ya se puede dibujar
bool glb_upload(struct glb *glb);
void glb_release_textures(struct glb *glb);
// Dibuja con la técnica Model; los parámetros comunes (luz, cámara y ejes) ya deben estar puestos
void glb_draw(struct glb *glb, gs_effect_t *effect, const float axes[3][3]);
