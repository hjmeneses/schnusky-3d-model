/*
 * Lee un archivo en otro hilo, para no detener el video. SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <obs-module.h>
#include <util/threading.h>

struct loader {
	// Corre en el hilo. Devuelve NULL si no se pudo; si cancel se enciende, puede dejarlo a medias
	void *(*load)(const char *path, const volatile bool *cancel);
	void (*discard)(void *result);

	char *wanted;  // el archivo pedido, o NULL
	char *current; // el que está leyendo el hilo o ya se entregó
	pthread_t thread;
	bool running;
	volatile bool done, cancel;
	void *result;
};

void loader_request(struct loader *loader, const char *path);
// Una vez por cuadro. Devuelve true cuando hay algo nuevo; result es NULL si falló o si ya no se pide nada
bool loader_poll(struct loader *loader, void **result);
void loader_free(struct loader *loader);
