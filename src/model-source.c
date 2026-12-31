/*
 * Fuente "Modelo 3D": un globo o un modelo .glb que gira y se acerca al pasar de una escena a otra.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * La misma fuente se pone en varias escenas y guarda una pose para cada una. En cada cuadro se mira a
 * qué escena va el programa (desde que empieza la transición, no al terminar) y, si cambió, el modelo
 * se mueve de donde esté a la pose de esa escena.
 *
 * Los deslizadores de Propiedades son la pose que se está acomodando. Al llegar a una escena con pose
 * guardada, toman sus valores.
 */
#include "glb.h"
#include "map-texture.h"
#include "mesh.h"
#include "motion.h"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <plugin-support.h>
#include <util/darray.h>
#include <util/dstr.h>

#include <graphics/matrix4.h>
#include <math.h>

#define S_MODEL "model"
#define S_MODEL_INFO "model_info"
#define S_TEXTURE "texture"
#define S_WIDTH "width"
#define S_HEIGHT "height"
#define S_SPIN "spin"
#define S_TIMING "timing"
#define S_DURATION "duration"
#define S_TURNS "extra_turns"
#define S_LIGHT_SIDE "light_side"
#define S_LIGHT_HEIGHT "light_height"
#define S_LIGHT_POWER "light_power"
#define S_AMBIENT "ambient"
#define S_NIGHT "night"
#define S_AIR "atmosphere"
#define S_AIR_COLOR "atmosphere_color"
#define S_POSES "poses"
#define S_SCENE_INFO "scene_info"
#define S_SAVE "save_pose"
#define S_FORGET "forget_pose"

#define P_SCENE_UUID "scene_uuid"

static const char *const axis_keys[POSE_AXES] = {"lon", "lat", "roll", "size", "pos_x", "pos_y"};

enum timing {
	TIMING_OWN,
	TIMING_TRANSITION,
};

/* Lo que se cuenta en Propiedades del archivo; lo escribe el hilo del video y lo lee la interfaz */
enum file_state {
	FILE_NONE,
	FILE_LOADING,
	FILE_READY,
	FILE_FAILED, // más enum glb_error
};

#define GLOBE_COLUMNS 192
#define GLOBE_ROWS 96
#define CAMERA_DISTANCE 6.0f
#define DEPTH_ROOM 1.5f            // lo que cabe delante y detrás del centro
#define AIR_QUAD 3                 // el mismo tamaño que supone PSAir
#define MAX_RENDER_PIXELS 9000000.0 // tope del dibujo al doble, para no gastar memoria en lienzos 4K
#define RELEASE_AFTER 10.0f        // segundos sin verse antes de soltar la memoria de video
#define FOLLOW_TRIES 5             // cuadros que se espera a que avance la transición

struct saved_pose {
	char *uuid;
	struct pose pose;
};

struct model {
	obs_source_t *source;

	uint32_t width, height;
	enum timing timing;
	double duration;
	int extra_turns;
	struct vec3 light_dir;
	float night, air;
	float light_power, ambient;
	struct vec4 air_color;
	DARRAY(struct saved_pose) poses;

	struct motion motion;
	struct pose sliders;    // lo último que se leyó de los ajustes
	struct pose from_scene; // lo que el plugin escribe en ellos al cambiar de escena
	bool scene_written;     // y todavía no regresa por update
	bool ready;             // ya se leyeron los ajustes una vez

	char *scene;   // uuid de la escena a la que va el programa
	char *program; // lo mismo, o el de su copia en modo estudio
	bool was_active;
	bool follow_pending; // falta medir cuánto dura la transición
	int follow_tries;
	float follow_time;
	struct pose follow_pose;

	// Uno de los dos: con archivo se dibuja el modelo; sin él, el globo
	bool use_file;
	struct loader file;
	struct glb *glb;
	volatile long file_state, triangles;
	struct map_texture map;
	gs_effect_t *effect;
	struct mesh globe;
	gs_texrender_t *big;    // al doble de tamaño, con profundidad
	gs_texrender_t *result; // al tamaño de la fuente
	bool dirty;
	float hidden_for;
};

/* ---- ajustes ---- */

static struct pose read_pose(obs_data_t *data)
{
	struct pose pose;
	for (int i = 0; i < POSE_AXES; i++)
		pose.v[i] = obs_data_get_double(data, axis_keys[i]);
	pose.spin = obs_data_get_double(data, S_SPIN);
	return pose;
}

static void write_pose(obs_data_t *data, const struct pose *pose)
{
	for (int i = 0; i < POSE_AXES; i++)
		obs_data_set_double(data, axis_keys[i], pose->v[i]);
	obs_data_set_double(data, S_SPIN, pose->spin);
}

static void free_poses(struct model *m)
{
	for (size_t i = 0; i < m->poses.num; i++)
		bfree(m->poses.array[i].uuid);
	da_free(m->poses);
}

static void read_poses(struct model *m, obs_data_t *settings)
{
	free_poses(m);
	obs_data_array_t *list = obs_data_get_array(settings, S_POSES);
	const size_t count = obs_data_array_count(list);
	for (size_t i = 0; i < count; i++) {
		obs_data_t *item = obs_data_array_item(list, i);
		struct saved_pose *saved = da_push_back_new(m->poses);
		saved->uuid = bstrdup(obs_data_get_string(item, P_SCENE_UUID));
		saved->pose = read_pose(item);
		obs_data_release(item);
	}
	obs_data_array_release(list);
}

static bool same_pose(const struct pose *a, const struct pose *b)
{
	for (int i = 0; i < POSE_AXES; i++)
		if (a->v[i] != b->v[i])
			return false;
	return a->spin == b->spin;
}

/* Solo lo que el usuario movió, para que ajustar un deslizador no regrese el giro al principio */
static void apply_sliders(struct model *m, const struct pose *now)
{
	// Los escribió el plugin al cambiar de escena: el modelo ya va para allá
	if (m->scene_written && same_pose(now, &m->from_scene)) {
		m->scene_written = false;
		return;
	}
	for (int i = 0; i < POSE_AXES; i++) {
		if (now->v[i] == m->sliders.v[i])
			continue;
		if (m->motion.moving)
			motion_set(&m->motion, now);
		else
			motion_set_axis(&m->motion, i, now->v[i]);
		m->follow_pending = false;
	}
	if (now->spin != m->sliders.spin)
		motion_set_spin(&m->motion, now->spin);
}

static void model_update(void *data, obs_data_t *settings)
{
	struct model *m = data;
	m->width = (uint32_t)obs_data_get_int(settings, S_WIDTH);
	m->height = (uint32_t)obs_data_get_int(settings, S_HEIGHT);
	m->timing = (enum timing)obs_data_get_int(settings, S_TIMING);
	m->duration = obs_data_get_double(settings, S_DURATION);
	m->extra_turns = (int)obs_data_get_int(settings, S_TURNS);

	const double side = RAD(obs_data_get_double(settings, S_LIGHT_SIDE));
	const double up = RAD(obs_data_get_double(settings, S_LIGHT_HEIGHT));
	vec3_set(&m->light_dir, (float)(cos(up) * sin(side)), (float)sin(up), (float)(cos(up) * cos(side)));
	m->night = (float)obs_data_get_double(settings, S_NIGHT) / 100.0f;
	m->air = (float)obs_data_get_double(settings, S_AIR) / 100.0f;
	vec4_from_rgba_srgb(&m->air_color, (uint32_t)obs_data_get_int(settings, S_AIR_COLOR));

	m->light_power = (float)obs_data_get_double(settings, S_LIGHT_POWER) / 100.0f;
	m->ambient = (float)obs_data_get_double(settings, S_AMBIENT) / 100.0f;

	const char *model = obs_data_get_string(settings, S_MODEL);
	const char *texture = obs_data_get_string(settings, S_TEXTURE);
	m->use_file = *model != 0;
	char *builtin = m->use_file || *texture ? NULL : obs_module_file("maps/earth.jpg");
	loader_request(&m->file, m->use_file ? model : NULL);
	map_texture_request(&m->map, m->use_file ? NULL : builtin ? builtin : texture);
	bfree(builtin);

	read_poses(m, settings);
	const struct pose now = read_pose(settings);
	if (m->ready)
		apply_sliders(m, &now);
	else
		motion_set(&m->motion, &now);
	m->sliders = now;
	m->ready = true;
	m->dirty = true;
}

static void model_defaults(obs_data_t *settings)
{
	struct obs_video_info ovi;
	const bool known = obs_get_video_info(&ovi);
	obs_data_set_default_int(settings, S_WIDTH, known ? ovi.base_width : 1920);
	obs_data_set_default_int(settings, S_HEIGHT, known ? ovi.base_height : 1080);
	obs_data_set_default_double(settings, "lon", -40.0);
	obs_data_set_default_double(settings, "lat", 15.0);
	obs_data_set_default_double(settings, "size", 80.0);
	obs_data_set_default_double(settings, S_SPIN, 4.0);
	obs_data_set_default_int(settings, S_TIMING, TIMING_OWN);
	obs_data_set_default_double(settings, S_DURATION, 2.0);
	obs_data_set_default_double(settings, S_LIGHT_SIDE, -45.0);
	obs_data_set_default_double(settings, S_LIGHT_HEIGHT, 25.0);
	obs_data_set_default_double(settings, S_LIGHT_POWER, 100.0);
	obs_data_set_default_double(settings, S_AMBIENT, 100.0);
	obs_data_set_default_double(settings, S_NIGHT, 85.0);
	obs_data_set_default_double(settings, S_AIR, 60.0);
	obs_data_set_default_int(settings, S_AIR_COLOR, 0xFFFFB46E);
}

/* ---- cambio de escena ---- */

static const struct saved_pose *find_pose(const struct model *m, const char *uuid)
{
	for (size_t i = 0; i < m->poses.num; i++)
		if (strcmp(m->poses.array[i].uuid, uuid) == 0)
			return &m->poses.array[i];
	return NULL;
}

/* En modo estudio, OBS manda al programa una copia privada de la escena, con el mismo nombre */
static char *scene_uuid(obs_source_t *scene)
{
	obs_source_t *original = obs_get_source_by_name(obs_source_get_name(scene));
	char *uuid = bstrdup(obs_source_get_uuid(original ? original : scene));
	obs_source_release(original);
	return uuid;
}

struct slider_task {
	obs_weak_source_t *source;
	struct pose pose;
};

static void write_sliders(void *param)
{
	struct slider_task *task = param;
	obs_source_t *source = obs_weak_source_get_source(task->source);
	if (source) {
		obs_data_t *settings = obs_source_get_settings(source);
		write_pose(settings, &task->pose);
		obs_data_release(settings);
		obs_source_update(source, NULL);
		obs_source_update_properties(source);
		obs_source_release(source);
	}
	obs_weak_source_release(task->source);
	bfree(task);
}

static void go_to_scene(struct model *m, const struct pose *pose, bool animate, float transition_time)
{
	m->from_scene = *pose;
	m->scene_written = true;
	struct slider_task *task = bzalloc(sizeof(*task));
	task->source = obs_source_get_weak_source(m->source);
	task->pose = *pose;
	obs_queue_task(OBS_TASK_UI, write_sliders, task, false);

	m->follow_pending = false;
	m->dirty = true;
	if (!animate) {
		motion_set(&m->motion, pose);
	} else if (m->timing == TIMING_TRANSITION) {
		m->follow_pending = true;
		m->follow_pose = *pose;
		m->follow_tries = 0;
		m->follow_time = transition_time;
	} else {
		motion_go(&m->motion, pose, m->duration, m->extra_turns);
	}
}

/* OBS no dice cuánto dura una transición: se mide con lo que avanza de un cuadro al siguiente. El primer
 * avance no sirve, porque la transición empieza a medio cuadro. Un corte no avanza, ni tampoco la barra
 * del modo estudio si está quieta: ahí se usa la duración propia. */
static void measure_transition(struct model *m, bool running, float time, float seconds)
{
	double duration = m->duration;
	if (running && time < 1.0f && m->follow_tries++ < FOLLOW_TRIES) {
		const float step = time - m->follow_time;
		const bool whole_frame = m->follow_time > 0.0f && step > 0.0f;
		m->follow_time = time;
		if (!whole_frame)
			return;
		duration = seconds / step * (1.0f - time);
	}
	m->follow_pending = false;
	motion_go(&m->motion, &m->follow_pose, duration, m->extra_turns);
}

static void watch_scene(struct model *m, float seconds)
{
	obs_source_t *program = obs_get_output_source(0);
	obs_source_t *scene = NULL;
	float time = 1.0f;
	bool running = false;
	if (program && obs_source_get_type(program) == OBS_SOURCE_TYPE_TRANSITION) {
		scene = obs_transition_get_active_source(program);
		time = obs_transition_get_time(program);
		obs_source_t *next = obs_transition_get_source(program, OBS_TRANSITION_SOURCE_B);
		running = next && next == scene;
		obs_source_release(next);
	} else {
		scene = obs_source_get_ref(program);
	}

	if (m->follow_pending)
		measure_transition(m, running, time, seconds);

	if (scene && (!m->program || strcmp(m->program, obs_source_get_uuid(scene)) != 0)) {
		bfree(m->program);
		m->program = bstrdup(obs_source_get_uuid(scene));
		char *uuid = scene_uuid(scene);
		if (!m->scene || strcmp(m->scene, uuid) != 0) {
			const struct saved_pose *saved = find_pose(m, uuid);
			// Si no se estaba viendo, no hay de dónde moverse: aparece ya en su pose
			if (saved)
				go_to_scene(m, &saved->pose, m->scene && m->was_active, time);
			bfree(m->scene);
			m->scene = uuid;
		} else {
			bfree(uuid);
		}
	}
	m->was_active = obs_source_active(m->source);
	obs_source_release(scene);
	obs_source_release(program);
}

/* ---- archivo del modelo ---- */

static void free_glb(void *glb)
{
	glb_free(glb);
}

static void *load_glb(const char *path, const volatile bool *cancel)
{
	return glb_load(path, cancel);
}

static void refresh_properties(void *param)
{
	obs_source_t *source = obs_weak_source_get_source(param);
	if (source)
		obs_source_update_properties(source);
	obs_source_release(source);
	obs_weak_source_release(param);
}

static void set_file_state(struct model *m, long state)
{
	if (os_atomic_set_long(&m->file_state, state) != state)
		obs_queue_task(OBS_TASK_UI, refresh_properties, obs_source_get_weak_source(m->source), false);
}

static void poll_file(struct model *m)
{
	void *loaded;
	if (!loader_poll(&m->file, &loaded)) {
		if (m->file.running)
			set_file_state(m, FILE_LOADING);
		return;
	}
	glb_free(m->glb);
	m->glb = loaded;
	m->dirty = true;
	os_atomic_set_long(&m->triangles, m->glb ? (long)m->glb->triangles : 0);
	const enum glb_error error = m->glb ? m->glb->error : GLB_UNREADABLE;
	set_file_state(m, !m->use_file ? FILE_NONE : error == GLB_OK ? FILE_READY : FILE_FAILED + (long)error);
}

/* ---- dibujo ---- */

static void drop_targets(struct model *m)
{
	gs_texrender_destroy(m->big);
	gs_texrender_destroy(m->result);
	m->big = NULL;
	m->result = NULL;
	m->dirty = true;
}

static void model_tick(void *data, float seconds)
{
	struct model *m = data;
	watch_scene(m, seconds);
	if (motion_tick(&m->motion, seconds))
		m->dirty = true;

	// Aunque no se vea: si se cargara al aparecer, el modelo llegaría tarde a la transición
	if (map_texture_poll(&m->map))
		m->dirty = true;
	poll_file(m);

	if (obs_source_showing(m->source)) {
		m->hidden_for = 0.0f;
	} else if (m->hidden_for < RELEASE_AFTER) {
		m->hidden_for += seconds;
		if (m->hidden_for >= RELEASE_AFTER) {
			obs_enter_graphics();
			drop_targets(m);
			map_texture_release(&m->map);
			if (m->glb)
				glb_release_textures(m->glb);
			obs_leave_graphics();
		}
	}
}

static void set_float(gs_effect_t *effect, const char *name, float value)
{
	gs_effect_set_float(gs_effect_get_param_by_name(effect, name), value);
}

static void set_vec3(gs_effect_t *effect, const char *name, const struct vec3 *value)
{
	gs_effect_set_vec3(gs_effect_get_param_by_name(effect, name), value);
}

/* La cámara no se mueve: el tamaño y la posición recortan otra ventana de lo que ve. Así el globo sale
 * redondo aunque esté en una esquina, y acercarse no cambia la perspectiva. */
static void set_camera(const struct model *m, float outline)
{
	const float half_h = outline * 100.0f / (float)motion_get(&m->motion, POSE_SIZE);
	const float half_w = half_h * (float)m->width / (float)m->height;
	const float x = -(float)motion_get(&m->motion, POSE_X) / 100.0f * 2.0f * half_w;
	const float y = -(float)motion_get(&m->motion, POSE_Y) / 100.0f * 2.0f * half_h;
	const float z_near = CAMERA_DISTANCE - DEPTH_ROOM, z_far = CAMERA_DISTANCE + DEPTH_ROOM;
	const float k = z_near / CAMERA_DISTANCE;

	gs_frustum((x - half_w) * k, (x + half_w) * k, (y - half_h) * k, (y + half_h) * k, z_near, z_far);
	gs_matrix_identity();
	gs_matrix_translate3f(0.0f, 0.0f, -CAMERA_DISTANCE);
	gs_matrix_scale3f(1.0f, -1.0f, 1.0f); // en OBS, +y es hacia abajo
}

/* libobs olvida los parámetros al terminar cada técnica: hay que ponerlos antes de cada una */
static void set_light(const struct model *m, float outline)
{
	gs_effect_t *e = m->effect;
	struct vec3 air_color;
	vec3_set(&air_color, m->air_color.x, m->air_color.y, m->air_color.z);
	set_vec3(e, "light_dir", &m->light_dir);
	set_vec3(e, "air_color", &air_color);
	set_float(e, "night", m->night);
	set_float(e, "air", m->air);
	set_float(e, "outline_radius", outline);
}

static void draw_subject(struct model *m, gs_texture_t *map)
{
	gs_effect_t *e = m->effect;
	const float outline = 1.0f / sqrtf(1.0f - 1.0f / (CAMERA_DISTANCE * CAMERA_DISTANCE));
	float axes[3][3];
	motion_rotation(&m->motion, axes);
	static const char *const names[3] = {"axis_x", "axis_y", "axis_z"};
	for (int i = 0; i < 3; i++) {
		struct vec3 axis;
		vec3_set(&axis, axes[i][0], axes[i][1], axes[i][2]);
		set_vec3(e, names[i], &axis);
	}
	set_float(e, "camera_distance", CAMERA_DISTANCE);

	set_camera(m, outline);
	gs_enable_depth_test(true);
	gs_depth_function(GS_LESS);
	gs_enable_blending(true);
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	if (m->use_file) {
		set_vec3(e, "light_dir", &m->light_dir);
		set_float(e, "light_power", m->light_power);
		set_float(e, "ambient", m->ambient);
		glb_draw(m->glb, e, axes);
		gs_enable_depth_test(false);
		return;
	}

	set_light(m, outline);
	gs_effect_set_texture_srgb(gs_effect_get_param_by_name(e, "image"), map);
	while (gs_effect_loop(e, "Globe"))
		mesh_draw(&m->globe);
	if (m->air > 0.0f) {
		gs_matrix_translate3f(-AIR_QUAD * 0.5f, -AIR_QUAD * 0.5f, 0.0f);
		set_light(m, outline);
		while (gs_effect_loop(e, "Air"))
			gs_draw_sprite(NULL, 0, AIR_QUAD, AIR_QUAD);
	}
	gs_enable_depth_test(false);
}

static bool begin_target(gs_texrender_t **target, enum gs_zstencil_format depth, uint32_t w, uint32_t h)
{
	if (!*target)
		*target = gs_texrender_create(GS_RGBA, depth);
	gs_texrender_reset(*target);
	if (!gs_texrender_begin(*target, w, h))
		return false;
	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(depth == GS_ZS_NONE ? GS_CLEAR_COLOR : GS_CLEAR_COLOR | GS_CLEAR_DEPTH, &clear, 1.0f, 0);
	return true;
}

static void redraw(struct model *m, gs_texture_t *map)
{
	const double pixels = (double)m->width * m->height;
	const double scale = fmax(1.0, fmin(2.0, sqrt(MAX_RENDER_PIXELS / pixels)));
	const uint32_t w = (uint32_t)(m->width * scale), h = (uint32_t)(m->height * scale);
	const enum gs_cull_mode cull = gs_get_cull_mode();
	const bool srgb = gs_framebuffer_srgb_enabled();
	gs_blend_state_push();
	gs_set_cull_mode(GS_NEITHER);
	gs_enable_framebuffer_srgb(true);

	if (begin_target(&m->big, GS_Z24_S8, w, h)) {
		draw_subject(m, map);
		gs_texrender_end(m->big);
	}
	if (begin_target(&m->result, GS_ZS_NONE, m->width, m->height)) {
		gs_ortho(0.0f, (float)m->width, 0.0f, (float)m->height, -1.0f, 1.0f);
		gs_enable_blending(false);
		gs_effect_set_texture_srgb(gs_effect_get_param_by_name(m->effect, "image"),
					   gs_texrender_get_texture(m->big));
		while (gs_effect_loop(m->effect, "Copy"))
			gs_draw_sprite(NULL, 0, m->width, m->height);
		gs_texrender_end(m->result);
	}

	gs_enable_framebuffer_srgb(srgb);
	gs_set_cull_mode(cull);
	gs_blend_state_pop();
}

static void model_render(void *data, gs_effect_t *unused)
{
	UNUSED_PARAMETER(unused);
	struct model *m = data;
	gs_texture_t *map = m->use_file ? NULL : map_texture_get(&m->map);
	const bool ready = m->use_file ? m->glb && m->glb->error == GLB_OK && glb_upload(m->glb)
				       : m->globe.vertices && map;
	if (!m->effect || !ready)
		return;

	// Quieto no se vuelve a dibujar; y aunque salga en varias vistas, se dibuja una vez por cuadro
	if (m->dirty) {
		redraw(m, map);
		m->dirty = false;
	}
	gs_texture_t *result = gs_texrender_get_texture(m->result);
	if (!result)
		return;

	const bool srgb = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(true);
	gs_blend_state_push();
	gs_enable_blending(true);
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	gs_effect_t *plain = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_effect_set_texture_srgb(gs_effect_get_param_by_name(plain, "image"), result);
	while (gs_effect_loop(plain, "Draw"))
		gs_draw_sprite(result, 0, m->width, m->height);
	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(srgb);
}

static uint32_t model_width(void *data)
{
	return ((struct model *)data)->width;
}

static uint32_t model_height(void *data)
{
	return ((struct model *)data)->height;
}

/* ---- poses guardadas (hilo de la interfaz) ---- */

/* La escena que se está acomodando: la de vista previa en modo estudio, o la del programa */
static obs_source_t *edited_scene(void)
{
	return obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
							  : obs_frontend_get_current_scene();
}

static size_t find_item(obs_data_array_t *list, const char *uuid)
{
	const size_t count = obs_data_array_count(list);
	size_t found = DARRAY_INVALID;
	for (size_t i = 0; i < count && found == DARRAY_INVALID; i++) {
		obs_data_t *item = obs_data_array_item(list, i);
		if (strcmp(obs_data_get_string(item, P_SCENE_UUID), uuid) == 0)
			found = i;
		obs_data_release(item);
	}
	return found;
}

static void describe_scene(obs_properties_t *props, obs_data_t *settings)
{
	obs_source_t *scene = edited_scene();
	obs_data_array_t *list = obs_data_get_array(settings, S_POSES);
	const size_t found = scene && list ? find_item(list, obs_source_get_uuid(scene)) : DARRAY_INVALID;
	const char *text = !scene ? "Scene.None" : found == DARRAY_INVALID ? "Scene.Unsaved" : "Scene.Saved";
	struct dstr line = {0};
	dstr_copy(&line, obs_module_text(text));
	dstr_replace(&line, "%1", scene ? obs_source_get_name(scene) : "");
	obs_property_set_description(obs_properties_get(props, S_SCENE_INFO), line.array);
	obs_property_set_enabled(obs_properties_get(props, S_SAVE), scene != NULL);
	obs_property_set_enabled(obs_properties_get(props, S_FORGET), found != DARRAY_INVALID);
	dstr_free(&line);
	obs_data_array_release(list);
	obs_source_release(scene);
}

static bool change_pose(obs_properties_t *props, struct model *m, bool save)
{
	obs_source_t *scene = edited_scene();
	if (!scene)
		return false;
	obs_data_t *settings = obs_source_get_settings(m->source);
	obs_data_array_t *list = obs_data_get_array(settings, S_POSES);
	if (!list)
		list = obs_data_array_create();
	const size_t found = find_item(list, obs_source_get_uuid(scene));
	if (found != DARRAY_INVALID)
		obs_data_array_erase(list, found);
	if (save) {
		const struct pose pose = read_pose(settings);
		obs_data_t *item = obs_data_create();
		obs_data_set_string(item, P_SCENE_UUID, obs_source_get_uuid(scene));
		write_pose(item, &pose);
		obs_data_array_push_back(list, item);
		obs_data_release(item);
	}
	obs_data_set_array(settings, S_POSES, list);
	obs_source_update(m->source, NULL);
	describe_scene(props, settings);
	obs_data_array_release(list);
	obs_data_release(settings);
	obs_source_release(scene);
	return true;
}

static bool on_save(obs_properties_t *props, obs_property_t *property, void *data)
{
	UNUSED_PARAMETER(property);
	return change_pose(props, data, true);
}

static bool on_forget(obs_properties_t *props, obs_property_t *property, void *data)
{
	UNUSED_PARAMETER(property);
	return change_pose(props, data, false);
}

/* ---- propiedades ---- */

static void describe_file(obs_properties_t *props, const struct model *m)
{
	const long state = os_atomic_load_long(&m->file_state);
	const char *text = state == FILE_LOADING                         ? "File.Loading"
			   : state == FILE_READY                         ? "File.Ready"
			   : state == FILE_FAILED + (long)GLB_COMPRESSED ? "File.Compressed"
			   : state == FILE_FAILED + (long)GLB_EMPTY      ? "File.Empty"
									 : "File.Unreadable";
	struct dstr line = {0}, count = {0};
	dstr_copy(&line, obs_module_text(text));
	dstr_printf(&count, "%ld", os_atomic_load_long(&m->triangles));
	dstr_replace(&line, "%1", count.array);
	obs_property_set_description(obs_properties_get(props, S_MODEL_INFO), line.array);
	dstr_free(&count);
	dstr_free(&line);
}

/* Cada cosa enseña solo sus ajustes. El globo es un mapa: longitud y latitud; un modelo solo gira */
static bool model_changed(obs_properties_t *props, obs_property_t *property, obs_data_t *settings)
{
	UNUSED_PARAMETER(property);
	const bool file = *obs_data_get_string(settings, S_MODEL) != 0;
	static const char *const only_globe[] = {S_TEXTURE, S_NIGHT, S_AIR, S_AIR_COLOR};
	static const char *const only_file[] = {S_MODEL_INFO, S_LIGHT_POWER, S_AMBIENT};
	for (size_t i = 0; i < OBS_COUNTOF(only_globe); i++)
		obs_property_set_visible(obs_properties_get(props, only_globe[i]), !file);
	for (size_t i = 0; i < OBS_COUNTOF(only_file); i++)
		obs_property_set_visible(obs_properties_get(props, only_file[i]), file);
	obs_property_set_description(obs_properties_get(props, "lon"),
				     obs_module_text(file ? "TurnSide" : "Longitude"));
	obs_property_set_description(obs_properties_get(props, "lat"), obs_module_text(file ? "TurnUp" : "Latitude"));
	return true;
}

static obs_property_t *add_slider(obs_properties_t *props, const char *key, const char *text, double min, double max,
				  double step, const char *suffix)
{
	obs_property_t *p = obs_properties_add_float_slider(props, key, obs_module_text(text), min, max, step);
	obs_property_float_set_suffix(p, suffix);
	return p;
}

static obs_properties_t *model_properties(void *data)
{
	struct model *m = data;
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p;

	p = obs_properties_add_path(props, S_MODEL, obs_module_text("File"), OBS_PATH_FILE, "glTF (*.glb)", NULL);
	obs_property_set_long_description(p, obs_module_text("File.Description"));
	obs_property_set_modified_callback(p, model_changed);
	obs_properties_add_text(props, S_MODEL_INFO, "", OBS_TEXT_INFO);

	obs_properties_t *pose = obs_properties_create();
	add_slider(pose, "lon", "Longitude", -180.0, 180.0, 0.1, "°");
	add_slider(pose, "lat", "Latitude", -90.0, 90.0, 0.1, "°");
	add_slider(pose, "roll", "Roll", -180.0, 180.0, 0.1, "°");
	p = add_slider(pose, "size", "Size", 5.0, 800.0, 0.5, " %");
	obs_property_set_long_description(p, obs_module_text("Size.Description"));
	add_slider(pose, "pos_x", "PosX", -100.0, 100.0, 0.1, " %");
	add_slider(pose, "pos_y", "PosY", -100.0, 100.0, 0.1, " %");
	p = add_slider(pose, S_SPIN, "Spin", -90.0, 90.0, 0.5, " °/s");
	obs_property_set_long_description(p, obs_module_text("Spin.Description"));
	obs_properties_add_text(pose, S_SCENE_INFO, "", OBS_TEXT_INFO);
	obs_properties_add_button2(pose, S_SAVE, obs_module_text("SavePose"), on_save, m);
	obs_properties_add_button2(pose, S_FORGET, obs_module_text("ForgetPose"), on_forget, m);
	obs_properties_add_group(props, "pose", obs_module_text("Pose"), OBS_GROUP_NORMAL, pose);

	obs_properties_t *move = obs_properties_create();
	p = obs_properties_add_list(move, S_TIMING, obs_module_text("Timing"), OBS_COMBO_TYPE_LIST,
				    OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, obs_module_text("Timing.Own"), TIMING_OWN);
	obs_property_list_add_int(p, obs_module_text("Timing.Transition"), TIMING_TRANSITION);
	p = add_slider(move, S_DURATION, "Duration", 0.0, 15.0, 0.1, " s");
	obs_property_set_long_description(p, obs_module_text("Duration.Description"));
	p = obs_properties_add_int_slider(move, S_TURNS, obs_module_text("ExtraTurns"), 0, 5, 1);
	obs_property_set_long_description(p, obs_module_text("ExtraTurns.Description"));
	obs_properties_add_group(props, "move", obs_module_text("Move"), OBS_GROUP_NORMAL, move);

	obs_properties_t *look = obs_properties_create();
	p = obs_properties_add_path(look, S_TEXTURE, obs_module_text("Texture"), OBS_PATH_FILE,
				    "(*.jpg *.jpeg *.png *.bmp *.tga);;(*.*)", NULL);
	obs_property_set_long_description(p, obs_module_text("Texture.Description"));
	add_slider(look, S_LIGHT_SIDE, "LightSide", -180.0, 180.0, 1.0, "°");
	add_slider(look, S_LIGHT_HEIGHT, "LightHeight", -90.0, 90.0, 1.0, "°");
	add_slider(look, S_LIGHT_POWER, "LightPower", 0.0, 300.0, 1.0, " %");
	add_slider(look, S_AMBIENT, "Ambient", 0.0, 300.0, 1.0, " %");
	add_slider(look, S_NIGHT, "Night", 0.0, 100.0, 1.0, " %");
	add_slider(look, S_AIR, "Atmosphere", 0.0, 100.0, 1.0, " %");
	obs_properties_add_color(look, S_AIR_COLOR, obs_module_text("AtmosphereColor"));
	obs_properties_add_group(props, "look", obs_module_text("Look"), OBS_GROUP_NORMAL, look);

	p = obs_properties_add_int(props, S_WIDTH, obs_module_text("Width"), 16, 7680, 1);
	obs_property_int_set_suffix(p, " px");
	p = obs_properties_add_int(props, S_HEIGHT, obs_module_text("Height"), 16, 7680, 1);
	obs_property_int_set_suffix(p, " px");

	if (m) {
		obs_data_t *settings = obs_source_get_settings(m->source);
		describe_scene(props, settings);
		describe_file(props, m);
		obs_data_release(settings);
	}
	return props;
}

/* ---- vida de la fuente ---- */

static const char *model_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("Model");
}

static void *model_create(obs_data_t *settings, obs_source_t *source)
{
	struct model *m = bzalloc(sizeof(*m));
	m->source = source;
	da_init(m->poses);
	map_texture_init(&m->map);
	m->file.load = load_glb;
	m->file.discard = free_glb;

	char *path = obs_module_file("effects/model.effect");
	char *error = NULL;
	obs_enter_graphics();
	m->effect = gs_effect_create_from_file(path, &error);
	mesh_create_globe(&m->globe, GLOBE_COLUMNS, GLOBE_ROWS);
	obs_leave_graphics();
	if (!m->effect)
		obs_log(LOG_ERROR, "could not load effects/model.effect: %s", error ? error : "file not found");
	bfree(error);
	bfree(path);

	model_update(m, settings);
	return m;
}

static void model_destroy(void *data)
{
	struct model *m = data;
	loader_free(&m->file);
	obs_enter_graphics();
	drop_targets(m);
	glb_free(m->glb);
	map_texture_free(&m->map);
	mesh_free(&m->globe);
	gs_effect_destroy(m->effect);
	obs_leave_graphics();
	free_poses(m);
	bfree(m->scene);
	bfree(m->program);
	bfree(m);
}

struct obs_source_info model_source = {
	.id = "schnusky_3d_model",
	.type = OBS_SOURCE_TYPE_INPUT,
	.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW | OBS_SOURCE_SRGB,
	.icon_type = OBS_ICON_TYPE_CUSTOM,
	.get_name = model_name,
	.create = model_create,
	.destroy = model_destroy,
	.update = model_update,
	.get_defaults = model_defaults,
	.get_properties = model_properties,
	.video_tick = model_tick,
	.video_render = model_render,
	.get_width = model_width,
	.get_height = model_height,
};
