/*
 * Lee modelos .glb sin abrir OBS y luego los daña al azar: ninguno debe tumbar el lector.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Uso: damage-models <copias dañadas por archivo> <archivo.glb> [...]
 * En Linux, con el detector de errores de memoria:
 *   gcc -g -O1 -fsanitize=address,undefined -Isrc -isystem deps/cgltf -isystem deps/stb \
 *     tests/damage-models.c src/glb.c src/image.c src/mesh.c src/third-party.c \
 *     -isystem /usr/include/obs $(pkg-config --cflags --libs libobs) -lm -o damage-models
 */
#include "../src/glb.h"

#include <util/platform.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COPY "dañado.glb"

static bool verbose = true;

// Sin módulo no hay carpeta de ajustes: aquí no se escriben texturas temporales
obs_module_t *obs_current_module(void)
{
	return NULL;
}

char *obs_module_get_config_path(obs_module_t *module, const char *file)
{
	(void)module;
	(void)file;
	return NULL;
}

void obs_log(int level, const char *format, ...)
{
	if (!verbose)
		return;
	va_list args;
	va_start(args, format);
	printf("  [%d] ", level);
	vprintf(format, args);
	printf("\n");
	va_end(args);
}

// Sin tarjeta de video, libobs avisa en cada intento de liberar algo de ella
static void no_log(int level, const char *format, va_list args, void *param)
{
	(void)level;
	(void)format;
	(void)args;
	(void)param;
}

static uint32_t next_random(uint32_t *state)
{
	*state ^= *state << 13;
	*state ^= *state >> 17;
	*state ^= *state << 5;
	return *state;
}

static void damage(uint8_t *bytes, size_t *size, uint32_t seed)
{
	uint32_t state = seed * 2654435761u + 1;
	const uint32_t json = *size > 20 ? *(const uint32_t *)(bytes + 12) : 0;
	const size_t text = json && json < *size - 20 ? json : *size - 20;
	const uint32_t changes = 1 + next_random(&state) % 4;
	for (uint32_t i = 0; i < changes; i++) {
		// Sobre todo números del JSON: índices, tamaños y posiciones que ya no cuadran
		size_t at = 20 + next_random(&state) % text;
		if (next_random(&state) % 4) {
			for (size_t k = 0; k < text && !(bytes[at] >= '0' && bytes[at] <= '9'); k++)
				at = 20 + (at - 20 + 1) % text;
			bytes[at] = (uint8_t)('0' + next_random(&state) % 10);
		} else {
			bytes[next_random(&state) % *size] = (uint8_t)next_random(&state);
		}
	}
	if (next_random(&state) % 16 == 0)
		*size = next_random(&state) % *size;
}

int main(int argc, char **argv)
{
	if (argc < 3)
		return 2;
	base_set_log_handler(no_log, NULL);
	if (!obs_startup("en-US", NULL, NULL))
		return 2;
	os_sleep_ms(200); // los hilos de libobs todavía están arrancando
	const long before = bnum_allocs();
	const volatile bool cancel = false;
	const int copies = atoi(argv[1]);
	int results[GLB_EMPTY + 1] = {0};
	for (int i = 2; i < argc; i++) {
		glb_free(glb_load(argv[i], &cancel));
		FILE *file = os_fopen(argv[i], "rb");
		if (!file)
			return 2;
		const size_t size = (size_t)os_fgetsize(file);
		uint8_t *original = bmalloc(size), *copy = bmalloc(size);
		if (fread(original, 1, size, file) != size)
			return 2;
		fclose(file);
		verbose = false;
		for (int k = 0; k < copies; k++) {
			size_t left = size;
			memcpy(copy, original, size);
			damage(copy, &left, (uint32_t)(i * 100000 + k));
			file = os_fopen(COPY, "wb");
			fwrite(copy, 1, left, file);
			fclose(file);
			struct glb *glb = glb_load(COPY, &cancel);
			results[glb->error]++;
			glb_free(glb);
		}
		verbose = true;
		bfree(original);
		bfree(copy);
	}
	os_unlink(COPY);
	const long leaked = bnum_allocs() - before;
	printf("dañados: %d se leyeron, %d ilegibles, %d comprimidos, %d vacíos; memoria sin soltar: %ld\n",
	       results[GLB_OK], results[GLB_UNREADABLE], results[GLB_COMPRESSED], results[GLB_EMPTY], leaked);
	obs_shutdown();
	return leaked != 0;
}
