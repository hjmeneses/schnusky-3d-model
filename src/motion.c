/*
 * Movimiento entre poses. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "motion.h"

#include <math.h>

#define DEG_TO_RAD (3.14159265358979323846 / 180.0)
#define MIN_SIZE 0.1

static double to_inner(enum pose_axis axis, double value)
{
	return axis == POSE_SIZE ? log(value > MIN_SIZE ? value : MIN_SIZE) : value;
}

// El mismo ángulo, entre -180 y 180
static double wrap180(double a)
{
	a = fmod(a + 180.0, 360.0);
	return a < 0.0 ? a + 180.0 : a - 180.0;
}

static bool is_angle(int axis)
{
	return axis == POSE_LON || axis == POSE_LAT || axis == POSE_ROLL;
}

/* El modelo gira hacia el este, así que el punto que queda al frente se va hacia el oeste */
void motion_set_spin(struct motion *m, double spin)
{
	if (m->moving)
		m->to_vel[POSE_LON] = -spin;
	else
		m->vel[POSE_LON] = -spin;
}

void motion_set(struct motion *m, const struct pose *pose)
{
	m->moving = false;
	for (int i = 0; i < POSE_AXES; i++) {
		m->pos[i] = to_inner(i, pose->v[i]);
		m->vel[i] = 0.0;
	}
	motion_set_spin(m, pose->spin);
}

void motion_set_axis(struct motion *m, enum pose_axis axis, double value)
{
	m->pos[axis] = to_inner(axis, value);
}

void motion_go(struct motion *m, const struct pose *pose, double duration, int turns)
{
	if (duration <= 0.0) {
		motion_set(m, pose);
		return;
	}
	for (int i = 0; i < POSE_AXES; i++) {
		if (is_angle(i))
			m->pos[i] = wrap180(m->pos[i]);
		m->from[i] = m->pos[i];
		m->from_vel[i] = m->vel[i];
		m->to_vel[i] = 0.0;
		const double target = to_inner(i, pose->v[i]);
		m->to[i] = is_angle(i) ? m->from[i] + wrap180(target - m->from[i]) : target;
	}
	// Las vueltas de más siguen el lado por el que ya iba a girar
	m->to[POSE_LON] += (m->to[POSE_LON] >= m->from[POSE_LON] ? 360.0 : -360.0) * turns;
	m->t = 0.0;
	m->duration = duration;
	m->moving = true;
	motion_set_spin(m, pose->spin);
}

/* Curva de quinto grado: empieza y termina con la posición y la velocidad pedidas y sin aceleración */
static void step_axis(struct motion *m, int i, double s)
{
	const double T = m->duration;
	const double s2 = s * s, s3 = s2 * s, s4 = s3 * s;
	const double end = s3 * (10.0 - 15.0 * s + 6.0 * s2);
	const double in = s - 6.0 * s3 + 8.0 * s4 - 3.0 * s4 * s;
	const double out = -4.0 * s3 + 7.0 * s4 - 3.0 * s4 * s;
	const double d_end = 30.0 * s2 - 60.0 * s3 + 30.0 * s4;
	const double d_in = 1.0 - 18.0 * s2 + 32.0 * s3 - 15.0 * s4;
	const double d_out = -12.0 * s2 + 28.0 * s3 - 15.0 * s4;
	const double way = m->to[i] - m->from[i];

	m->pos[i] = m->from[i] + way * end + T * (m->from_vel[i] * in + m->to_vel[i] * out);
	m->vel[i] = way * d_end / T + m->from_vel[i] * d_in + m->to_vel[i] * d_out;
}

bool motion_tick(struct motion *m, double seconds)
{
	if (!m->moving) {
		if (m->vel[POSE_LON] == 0.0)
			return false;
		m->pos[POSE_LON] = wrap180(m->pos[POSE_LON] + m->vel[POSE_LON] * seconds);
		return true;
	}

	m->t += seconds;
	if (m->t < m->duration) {
		for (int i = 0; i < POSE_AXES; i++)
			step_axis(m, i, m->t / m->duration);
		return true;
	}

	const double extra = m->t - m->duration;
	for (int i = 0; i < POSE_AXES; i++) {
		m->pos[i] = m->to[i] + m->to_vel[i] * extra;
		if (is_angle(i))
			m->pos[i] = wrap180(m->pos[i]);
		m->vel[i] = m->to_vel[i];
	}
	m->moving = false;
	return true;
}

double motion_get(const struct motion *m, enum pose_axis axis)
{
	return axis == POSE_SIZE ? exp(m->pos[axis]) : m->pos[axis];
}

void motion_rotation(const struct motion *m, float col[3][3])
{
	const double a = -m->pos[POSE_LON] * DEG_TO_RAD, b = m->pos[POSE_LAT] * DEG_TO_RAD;
	const double c = -m->pos[POSE_ROLL] * DEG_TO_RAD;
	for (int i = 0; i < 3; i++) {
		double x = i == 0, y = i == 1, z = i == 2, t;
		// la longitud pedida al frente
		t = x * cos(a) + z * sin(a);
		z = -x * sin(a) + z * cos(a);
		x = t;
		// la latitud pedida al frente
		t = y * cos(b) - z * sin(b);
		z = y * sin(b) + z * cos(b);
		y = t;
		// inclinación sobre la pantalla
		t = x * cos(c) - y * sin(c);
		y = x * sin(c) + y * cos(c);
		x = t;
		col[i][0] = (float)x;
		col[i][1] = (float)y;
		col[i][2] = (float)z;
	}
}
