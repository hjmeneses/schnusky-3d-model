/*
 * Movimiento entre poses: sin libobs ni gráficos, para poder probarlo solo (tests/test-motion.c).
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdbool.h>

enum pose_axis {
	POSE_LON,  // grados; el punto del modelo que queda al frente
	POSE_LAT,  // grados
	POSE_ROLL, // grados, a favor del reloj
	POSE_SIZE, // % de la altura de la fuente
	POSE_X,    // % del ancho, 0 = centro
	POSE_Y,    // % de la altura, 0 = centro, positivo = abajo
	POSE_AXES,
};

struct pose {
	double v[POSE_AXES];
	double spin; // giro continuo en grados por segundo, positivo = como gira la Tierra
};

struct motion {
	double pos[POSE_AXES]; // el tamaño va en logaritmo: así un acercamiento se ve parejo
	double vel[POSE_AXES];
	double from[POSE_AXES], from_vel[POSE_AXES];
	double to[POSE_AXES], to_vel[POSE_AXES];
	double t, duration;
	bool moving;
};

// Pone la pose de inmediato
void motion_set(struct motion *m, const struct pose *pose);
// Cambia un solo eje de inmediato, sin tocar los demás
void motion_set_axis(struct motion *m, enum pose_axis axis, double value);
void motion_set_spin(struct motion *m, double spin);
// Va a la pose en `duration` segundos por el lado más corto, con `turns` vueltas completas de más.
// Se puede llamar a medio camino: sale con la velocidad que traía, sin brincos.
void motion_go(struct motion *m, const struct pose *pose, double duration, int turns);
// Avanza; devuelve true si algo cambió
bool motion_tick(struct motion *m, double seconds);
double motion_get(const struct motion *m, enum pose_axis axis);
// Las tres columnas de la matriz de giro (a dónde van los ejes x, y, z del modelo).
// x = derecha, y = arriba, z = hacia la cámara
void motion_rotation(const struct motion *m, float col[3][3]);
