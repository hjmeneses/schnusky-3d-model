/* Pruebas del movimiento entre poses. SPDX-License-Identifier: GPL-2.0-or-later */
#include "../src/motion.h"

#include <math.h>
#include <stdio.h>

static int failures;

static void near_to(const char *what, double got, double want, double tolerance)
{
	if (fabs(got - want) <= tolerance)
		return;
	printf("FALLA %s: %.6f, se esperaba %.6f\n", what, got, want);
	failures++;
}

static struct pose make(double lon, double lat, double size, double spin)
{
	return (struct pose){{lon, lat, 0.0, size, 0.0, 0.0}, spin};
}

static void run(struct motion *m, double seconds)
{
	const int steps = (int)lround(seconds * 60.0);
	for (int i = 0; i < steps; i++)
		motion_tick(m, 1.0 / 60.0);
}

// Mayor cambio de velocidad de un cuadro a otro
static double worst_jolt(struct motion *m, double seconds)
{
	double worst = 0.0, last = motion_get(m, POSE_LON), last_step = NAN;
	for (int i = 0; i < (int)(seconds * 60.0); i++) {
		motion_tick(m, 1.0 / 60.0);
		double step = motion_get(m, POSE_LON) - last;
		if (step > 180.0)
			step -= 360.0;
		if (step < -180.0)
			step += 360.0;
		if (!isnan(last_step))
			worst = fmax(worst, fabs(step - last_step));
		last = motion_get(m, POSE_LON);
		last_step = step;
	}
	return worst;
}

int main(void)
{
	struct motion m = {0};
	struct pose a = make(0, 0, 80, 0), b = make(-102, 23, 200, 0);

	motion_set(&m, &a);
	motion_go(&m, &b, 2.0, 0);
	run(&m, 1.0);
	near_to("mitad del camino, longitud", motion_get(&m, POSE_LON), -51.0, 0.01);
	near_to("mitad del camino, tamaño", motion_get(&m, POSE_SIZE), sqrt(80.0 * 200.0), 0.01);
	run(&m, 1.1);
	near_to("llega, longitud", motion_get(&m, POSE_LON), -102.0, 1e-9);
	near_to("llega, latitud", motion_get(&m, POSE_LAT), 23.0, 1e-9);
	near_to("llega, tamaño", motion_get(&m, POSE_SIZE), 200.0, 1e-9);
	near_to("ya no se mueve", motion_tick(&m, 1.0), 0.0, 0.0);

	// De 170 a -170 son 20 grados cruzando el meridiano 180, no 340
	a = make(170, 0, 80, 0), b = make(-170, 0, 80, 0);
	motion_set(&m, &a);
	motion_go(&m, &b, 1.0, 0);
	near_to("lado corto", m.to[POSE_LON] - m.from[POSE_LON], 20.0, 1e-9);
	motion_set(&m, &a);
	motion_go(&m, &b, 1.0, 2);
	near_to("vueltas de más", m.to[POSE_LON] - m.from[POSE_LON], 740.0, 1e-9);
	run(&m, 1.1);
	near_to("vueltas de más, llega", motion_get(&m, POSE_LON), -170.0, 1e-9);

	// Llega girando: pasa por la longitud pedida y sigue a la velocidad del giro
	a = make(0, 0, 80, 0), b = make(40, 0, 80, 12);
	motion_set(&m, &a);
	motion_go(&m, &b, 1.0, 0);
	run(&m, 2.0);
	near_to("sigue girando", motion_get(&m, POSE_LON), 40.0 - 12.0, 0.01);

	// Otro cambio a medio camino: sin tirones
	a = make(0, 0, 80, 10), b = make(120, 0, 80, 0);
	motion_set(&m, &a);
	motion_go(&m, &b, 2.0, 0);
	run(&m, 0.9);
	const double before = m.vel[POSE_LON];
	motion_go(&m, &a, 2.0, 0);
	motion_tick(&m, 1e-6);
	near_to("conserva la velocidad", m.vel[POSE_LON], before, 0.01);
	near_to("tirón máximo por cuadro", worst_jolt(&m, 3.0) < 0.2, 1.0, 0.0);

	// El punto pedido queda al frente (0, 0, 1) y el norte arriba
	const double rad = 3.14159265358979323846 / 180.0;
	b = make(-99.13, 19.43, 100, 0);
	motion_set(&m, &b);
	float c[3][3];
	motion_rotation(&m, c);
	const double p[3] = {cos(19.43 * rad) * sin(-99.13 * rad), sin(19.43 * rad),
			     cos(19.43 * rad) * cos(-99.13 * rad)};
	for (int i = 0; i < 3; i++)
		near_to("punto al frente", p[0] * c[0][i] + p[1] * c[1][i] + p[2] * c[2][i], i == 2, 1e-6);
	near_to("norte arriba", c[1][0], 0.0, 1e-6);
	near_to("norte arriba (y)", c[1][1] > 0.9, 1.0, 0.0);

	printf(failures ? "%d fallas\n" : "movimiento: todo bien\n", failures);
	return failures != 0;
}
