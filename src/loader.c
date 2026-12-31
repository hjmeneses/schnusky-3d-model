/*
 * Lee un archivo en otro hilo, para no detener el video. SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "loader.h"

static void *load_thread(void *data)
{
	struct loader *loader = data;
	os_set_thread_name("schnusky-3d-model: archivo");
	loader->result = loader->load(loader->current, &loader->cancel);
	os_atomic_set_bool(&loader->done, true);
	return NULL;
}

static bool same_path(const char *a, const char *b)
{
	return a && b ? strcmp(a, b) == 0 : a == b;
}

void loader_request(struct loader *loader, const char *path)
{
	if (same_path(loader->wanted, path))
		return;
	bfree(loader->wanted);
	loader->wanted = path ? bstrdup(path) : NULL;
}

static void *finish(struct loader *loader)
{
	pthread_join(loader->thread, NULL);
	loader->running = false;
	void *result = loader->result;
	loader->result = NULL;
	return result;
}

bool loader_poll(struct loader *loader, void **result)
{
	const bool same = same_path(loader->wanted, loader->current);
	if (loader->running) {
		if (!same)
			os_atomic_set_bool(&loader->cancel, true);
		if (!os_atomic_load_bool(&loader->done))
			return false;
		void *loaded = finish(loader);
		if (same) {
			*result = loaded;
			return true;
		}
		if (loaded)
			loader->discard(loaded);
	}
	if (same)
		return false;

	bfree(loader->current);
	loader->current = loader->wanted ? bstrdup(loader->wanted) : NULL;
	if (loader->current) {
		os_atomic_set_bool(&loader->done, false);
		os_atomic_set_bool(&loader->cancel, false);
		loader->running = pthread_create(&loader->thread, NULL, load_thread, loader) == 0;
		if (loader->running)
			return false;
	}
	*result = NULL;
	return true;
}

void loader_free(struct loader *loader)
{
	if (loader->running) {
		os_atomic_set_bool(&loader->cancel, true);
		void *loaded = finish(loader);
		if (loaded)
			loader->discard(loaded);
	}
	bfree(loader->wanted);
	bfree(loader->current);
	loader->wanted = NULL;
	loader->current = NULL;
}
