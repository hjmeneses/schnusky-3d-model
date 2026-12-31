/*
 * Dibuja la fuente en tres escenas con libobs real y sin ventana, y guarda cuadros del programa durante
 * los cambios de escena. SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Uso: render-scenes [-gl] <carpeta de OBS> <dll del plugin> <carpeta data> <prefijo> [clave=valor ...]
 * La carpeta bin/64bit de OBS debe estar en PATH. clave=valor va a los ajustes de la fuente, salvo:
 *   transition=<id de la transición>
 *   canvas=8 | 10 | hdr    lienzo NV12, P010 SDR o P010 PQ
 *   wait=<segundos>        para que cargue el modelo antes del primer cuadro
 *   hide=<segundos>        al final, ese tiempo sin verse y de regreso
 *   output=1920x1080       tamaño del lienzo; lo normal es 1280x720
 *   near=<lon>,<lat>,<tamaño>  pose de la segunda escena, para ver algo de cerca
 */
#include <obs.h>
#include <util/dstr.h>
#include <util/platform.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int canvas_width = 1280, canvas_height = 720;

static int warnings;

static void log_handler(int level, const char *fmt, va_list args, void *param)
{
	(void)param;
	char line[4096];
	vsnprintf(line, sizeof(line), fmt, args);
	if (level <= LOG_WARNING) {
		warnings++;
		fprintf(stderr, "  [log] %s\n", line);
	} else if (strstr(line, "Loading up") || strstr(line, "loaded successfully") || strstr(line, " triangles,")) {
		printf("%s\n", line);
	}
}

// En OBS esto pasa al hilo de la interfaz; aquí basta con hacerlo
static void run_task(obs_task_t task, void *param, bool wait)
{
	(void)wait;
	task(param);
}

static bool load_module(const char *bin, const char *data)
{
	obs_module_t *module = NULL;
	return obs_open_module(&module, bin, data) == MODULE_SUCCESS && obs_init_module(module);
}

static bool load_core(const char *obs_dir, const char *name)
{
	struct dstr bin = {0}, data = {0};
	dstr_printf(&bin, "%s/core/%s/%s.dll", obs_dir, name, name);
	dstr_printf(&data, "%s/core/%s/data", obs_dir, name);
	if (!os_file_exists(bin.array)) {
		dstr_printf(&bin, "%s/obs-plugins/64bit/%s.dll", obs_dir, name);
		dstr_printf(&data, "%s/data/obs-plugins/%s/", obs_dir, name);
	}
	const bool ok = load_module(bin.array, data.array);
	if (!ok)
		fprintf(stderr, "no carga %s\n", bin.array);
	dstr_free(&bin);
	dstr_free(&data);
	return ok;
}

static void save_frame(const char *prefix, const char *name)
{
	obs_enter_graphics();
	// Pasa por aquí para que los lienzos de 8 bits, 10 bits y HDR salgan todos en sRGB de 8 bits
	gs_texrender_t *flat = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	if (gs_texrender_begin(flat, canvas_width, canvas_height)) {
		gs_effect_t *plain = obs_get_base_effect(OBS_EFFECT_DEFAULT);
		gs_ortho(0.0f, (float)canvas_width, 0.0f, (float)canvas_height, -100.0f, 100.0f);
		gs_enable_framebuffer_srgb(true);
		gs_enable_blending(false);
		gs_effect_set_texture_srgb(gs_effect_get_param_by_name(plain, "image"), obs_get_main_texture());
		while (gs_effect_loop(plain, "Draw"))
			gs_draw_sprite(NULL, 0, canvas_width, canvas_height);
		gs_enable_blending(true);
		gs_enable_framebuffer_srgb(false);
		gs_texrender_end(flat);
	}
	gs_stagesurf_t *stage = gs_stagesurface_create(canvas_width, canvas_height, GS_RGBA);
	gs_stage_texture(stage, gs_texrender_get_texture(flat));
	uint8_t *data;
	uint32_t linesize;
	if (gs_stagesurface_map(stage, &data, &linesize)) {
		struct dstr path = {0};
		dstr_printf(&path, "%s-%s.ppm", prefix, name);
		FILE *f = fopen(path.array, "wb");
		if (f) {
			fprintf(f, "P6\n%d %d\n255\n", canvas_width, canvas_height);
			for (int y = 0; y < canvas_height; y++) {
				for (int x = 0; x < canvas_width; x++) {
					fwrite(data + (size_t)y * linesize + (size_t)x * 4, 1, 3, f);
				}
			}
			fclose(f);
		}
		dstr_free(&path);
		gs_stagesurface_unmap(stage);
	}
	gs_stagesurface_destroy(stage);
	gs_texrender_destroy(flat);
	obs_leave_graphics();
}

/* Milisegundos de tarjeta de video por cuadro, con el modelo en movimiento */
static double gpu_ms(obs_source_t *model)
{
	double total = 0.0;
	int count = 0;
	obs_enter_graphics();
	gs_timer_range_t *range = gs_timer_range_create();
	gs_timer_t *timer = gs_timer_create();
	gs_texrender_t *target = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	obs_leave_graphics();
	for (int i = 0; i < 90; i++) {
		os_sleep_ms(17);
		obs_enter_graphics();
		gs_timer_range_begin(range);
		gs_timer_begin(timer);
		gs_texrender_reset(target);
		if (gs_texrender_begin(target, canvas_width, canvas_height)) {
			gs_ortho(0.0f, (float)canvas_width, 0.0f, (float)canvas_height, -100.0f, 100.0f);
			obs_source_video_render(model);
			gs_texrender_end(target);
		}
		gs_timer_end(timer);
		gs_timer_range_end(range);
		gs_flush();
		uint64_t ticks, frequency;
		bool disjoint;
		while (!gs_timer_range_get_data(range, &disjoint, &frequency))
			os_sleep_ms(1);
		while (!gs_timer_get_data(timer, &ticks))
			os_sleep_ms(1);
		if (!disjoint && i >= 10) {
			total += 1000.0 * (double)ticks / (double)frequency;
			count++;
		}
		obs_leave_graphics();
	}
	obs_enter_graphics();
	gs_texrender_destroy(target);
	gs_timer_destroy(timer);
	gs_timer_range_destroy(range);
	obs_leave_graphics();
	return count ? total / count : -1.0;
}

static obs_data_t *make_pose(obs_scene_t *scene, double lon, double lat, double size, double x, double y, double spin)
{
	obs_data_t *pose = obs_data_create();
	obs_data_set_string(pose, "scene_uuid", obs_source_get_uuid(obs_scene_get_source(scene)));
	obs_data_set_double(pose, "lon", lon);
	obs_data_set_double(pose, "lat", lat);
	obs_data_set_double(pose, "size", size);
	obs_data_set_double(pose, "pos_x", x);
	obs_data_set_double(pose, "pos_y", y);
	obs_data_set_double(pose, "spin", spin);
	return pose;
}

static void print_sliders(obs_source_t *model, const char *when)
{
	obs_data_t *s = obs_source_get_settings(model);
	printf("%-22s lon %.2f lat %.2f tamaño %.1f\n", when, obs_data_get_double(s, "lon"),
	       obs_data_get_double(s, "lat"), obs_data_get_double(s, "size"));
	obs_data_release(s);
}

static void print_lagged(const char *when)
{
	static uint32_t before;
	printf("cuadros atrasados %s: %u\n", when, obs_get_lagged_frames() - before);
	before = obs_get_lagged_frames();
}

int main(int argc, char **argv)
{
	const bool gl = argc > 1 && strcmp(argv[1], "-gl") == 0;
	char **arg = argv + 1 + gl;
	if (argc - gl < 5) {
		fprintf(stderr, "uso: render-scenes [-gl] <obs> <dll> <data> <prefijo> [clave=valor ...]\n");
		return 2;
	}
	const char *transition = "fade_transition", *canvas = "8";
	int hide = 0, wait = 2;
	double lon = -99.13, lat = 19.43, size = 220;
	for (int i = 4; i < argc - 1 - gl; i++) {
		if (strncmp(arg[i], "transition=", 11) == 0)
			transition = arg[i] + 11;
		else if (strncmp(arg[i], "canvas=", 7) == 0)
			canvas = arg[i] + 7;
		else if (strncmp(arg[i], "hide=", 5) == 0)
			hide = atoi(arg[i] + 5);
		else if (strncmp(arg[i], "wait=", 5) == 0)
			wait = atoi(arg[i] + 5);
		else if (strncmp(arg[i], "output=", 7) == 0)
			sscanf(arg[i] + 7, "%dx%d", &canvas_width, &canvas_height);
		else if (strncmp(arg[i], "near=", 5) == 0)
			sscanf(arg[i] + 5, "%lf,%lf,%lf", &lon, &lat, &size);
	}
	const bool hdr = strcmp(canvas, "hdr") == 0;

	base_set_log_handler(log_handler, NULL);
	if (!obs_startup("es-ES", getenv("TEMP"), NULL))
		return 2;
	obs_set_ui_task_handler(run_task);

	struct dstr path = {0}, graphics = {0};
	dstr_printf(&path, "%s/data/libobs/", arg[0]);
	obs_add_data_path(path.array);
	dstr_printf(&graphics, "%s/bin/64bit/%s", arg[0], gl ? "libobs-opengl" : "libobs-d3d11");
	struct obs_video_info ovi = {
		.graphics_module = graphics.array,
		.fps_num = 60,
		.fps_den = 1,
		.base_width = canvas_width,
		.base_height = canvas_height,
		.output_width = canvas_width,
		.output_height = canvas_height,
		.output_format = strcmp(canvas, "8") == 0 ? VIDEO_FORMAT_NV12 : VIDEO_FORMAT_P010,
		.colorspace = hdr ? VIDEO_CS_2100_PQ : VIDEO_CS_709,
		.range = VIDEO_RANGE_PARTIAL,
		.gpu_conversion = true,
		.scale_type = OBS_SCALE_BICUBIC,
	};
	// El plugin la usa para sus botones; libobs no la busca en PATH
	struct dstr frontend = {0};
	dstr_printf(&frontend, "%s/bin/64bit/obs-frontend-api.dll", arg[0]);
	os_dlopen(frontend.array);
	dstr_free(&frontend);

	struct obs_audio_info audio = {.samples_per_sec = 48000, .speakers = SPEAKERS_STEREO};
	if (obs_reset_video(&ovi) != OBS_VIDEO_SUCCESS || !obs_reset_audio(&audio) ||
	    !load_core(arg[0], "image-source") || !load_core(arg[0], "obs-transitions") ||
	    !load_module(arg[1], arg[2])) {
		fprintf(stderr, "no arranca\n");
		return 2;
	}

	obs_data_t *settings = obs_data_create();
	for (int i = 4; i < argc - 1 - gl; i++) {
		char *eq = strchr(arg[i], '='), *end = NULL;
		if (!eq)
			continue;
		*eq = 0;
		if (strcmp(arg[i], "transition") == 0 || strcmp(arg[i], "canvas") == 0 || strcmp(arg[i], "hide") == 0 ||
		    strcmp(arg[i], "wait") == 0 || strcmp(arg[i], "near") == 0 || strcmp(arg[i], "output") == 0)
			continue;
		const double number = strtod(eq + 1, &end);
		if (end != eq + 1 && *end == 0)
			obs_data_set_double(settings, arg[i], number);
		else
			obs_data_set_string(settings, arg[i], eq + 1);
	}

	// Un fondo de color por escena, para ver la transparencia y el fundido
	static const char *const names[3] = {"Inicio", "Mexico", "Charla"};
	static const long long colors[3] = {0xFF301808, 0xFF402010, 0xFFE8E0D8};
	obs_scene_t *scenes[3];
	obs_data_array_t *poses = obs_data_array_create();
	for (int i = 0; i < 3; i++) {
		scenes[i] = obs_scene_create(names[i]);
		obs_data_t *cs = obs_data_create();
		obs_data_set_int(cs, "color", colors[i]);
		obs_data_set_int(cs, "width", canvas_width);
		obs_data_set_int(cs, "height", canvas_height);
		obs_source_t *back = obs_source_create_private("color_source_v3", "fondo", cs);
		obs_scene_add(scenes[i], back);
		obs_source_release(back);
		obs_data_release(cs);
	}
	obs_data_t *pose[3] = {make_pose(scenes[0], 10, 15, 80, 0, 0, 6), make_pose(scenes[1], lon, lat, size, 0, 0, 0),
			       make_pose(scenes[2], 140, -10, 30, 33, 30, 12)};
	for (int i = 0; i < 3; i++) {
		obs_data_array_push_back(poses, pose[i]);
		obs_data_release(pose[i]);
	}
	obs_data_set_array(settings, "poses", poses);
	obs_data_array_release(poses);

	obs_source_t *model = obs_source_create("schnusky_3d_model", "modelo", settings, NULL);
	obs_data_release(settings);
	for (int i = 0; i < 3; i++)
		obs_scene_add(scenes[i], model);

	obs_source_t *fade = obs_source_create(transition, "transicion", NULL, NULL);
	obs_transition_set(fade, obs_scene_get_source(scenes[0]));
	obs_set_output_source(0, fade);
	os_sleep_ms((uint32_t)wait * 1000 + 500);
	print_sliders(model, "en Inicio");
	print_lagged("al cargar");
	save_frame(arg[3], "0-inicio");

	obs_transition_start(fade, OBS_TRANSITION_MODE_AUTO, 1000, obs_scene_get_source(scenes[1]));
	os_sleep_ms(500);
	save_frame(arg[3], "1-a-medio-fundido");
	os_sleep_ms(500);
	save_frame(arg[3], "2-a-medio-giro");
	os_sleep_ms(150);
	save_frame(arg[3], "2b-tras-el-fundido");
	os_sleep_ms(1350);
	print_sliders(model, "en Mexico");
	save_frame(arg[3], "3-mexico");

	obs_transition_start(fade, OBS_TRANSITION_MODE_AUTO, 1000, obs_scene_get_source(scenes[2]));
	os_sleep_ms(1000);
	save_frame(arg[3], "4-hacia-charla");
	os_sleep_ms(1600);
	print_sliders(model, "en Charla");
	save_frame(arg[3], "5-charla");

	print_lagged("en los cambios de escena");
	if (hide) {
		// Mexico no gira: al volver debe verse idéntico
		obs_transition_start(fade, OBS_TRANSITION_MODE_AUTO, 300, obs_scene_get_source(scenes[1]));
		os_sleep_ms(3000);
		save_frame(arg[3], "6-antes-de-ocultar");
		printf("oculto\n");
		fflush(stdout);
		obs_set_output_source(0, NULL);
		os_sleep_ms((uint32_t)hide * 1000);
		printf("de regreso (showing %d, active %d)\n", obs_source_showing(model), obs_source_active(model));
		fflush(stdout);
		obs_set_output_source(0, fade);
		os_sleep_ms(100);
		save_frame(arg[3], "7-de-regreso");
		os_sleep_ms(2000);
		print_lagged("al volver");
	}

	// Fuera del programa, para que cada cuadro lo dibuje la medición y no OBS
	obs_set_output_source(0, NULL);
	printf("tarjeta: %.2f ms por cuadro de %ux%u\n", gpu_ms(model), obs_source_get_width(model),
	       obs_source_get_height(model));
	obs_source_release(fade);
	for (int i = 0; i < 3; i++)
		obs_source_remove(obs_scene_get_source(scenes[i]));
	for (int i = 0; i < 3; i++)
		obs_scene_release(scenes[i]);
	obs_source_release(model);
	dstr_free(&path);
	dstr_free(&graphics);
	obs_shutdown();
	printf("avisos: %d, memoria sin soltar: %ld\n", warnings, bnum_allocs());
	return warnings != 0;
}
