/*
 * Modelos .glb (glTF 2.0). SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Todo se deja listo al cargar: las piezas quedan en su lugar, en la postura inicial si hay esqueleto, y
 * juntas las del mismo material. Así dibujar cuesta una llamada por material, sin importar en cuántas
 * piezas venga el archivo.
 */
#include "glb.h"

#include "stb-config.h"

#include <cgltf.h>
#include <plugin-support.h>
#include <stb_image.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/threading.h>

#include <math.h>

#define MAX_TEXTURE_SIDE 2048
#define UPLOAD_PER_FRAME (32u << 20)

enum alpha_mode {
	ALPHA_SOLID,
	ALPHA_CUT,
	ALPHA_BLEND,
};

struct material {
	struct vec4 base;
	struct vec3 emissive;
	float metallic, roughness, normal_scale, cutoff;
	float clear; // vidrio: 0 = nada, 1 = deja ver todo lo de atrás
	enum alpha_mode alpha;
	bool two_sided, unlit;
	int base_map, data_map, normal_map, glow_map; // índice en textures, o -1
};

struct glb_part {
	struct material material;
	DARRAY(struct vec3) points;
	DARRAY(struct vec3) normals;
	DARRAY(struct vec2) uvs;
	DARRAY(uint32_t) colors;
	DARRAY(uint32_t) indices;
	struct vec3 center;
	struct mesh mesh;
};

struct glb_texture {
	const cgltf_image *image, *occlusion; // para no repetirla
	enum image_kind kind;
	struct image pixels;
	gs_texture_t *texture;
};

/* ---- imágenes ---- */

static bool write_file(const char *path, const uint8_t *bytes, size_t size)
{
	FILE *file = os_fopen(path, "wb");
	if (!file)
		return false;
	const bool ok = fwrite(bytes, 1, size, file) == size;
	return fclose(file) == 0 && ok;
}
/* El decodificador de OBS solo lee archivos: se le presta uno temporal. Hace falta para los WebP y para
 * algunos JPEG progresivos que stb_image rechaza. */
static uint8_t *decode_with_obs(const cgltf_image *image, const uint8_t *bytes, int *w, int *h)
{
	const char *type = image->mime_type ? strchr(image->mime_type, '/') : NULL;
	struct dstr name = {0};
	dstr_printf(&name, "texture-%llx.%s", (unsigned long long)(uintptr_t)w, type ? type + 1 : "png");
	char *folder = obs_module_config_path(""), *path = obs_module_config_path(name.array);
	uint8_t *out = NULL;
	if (folder && path && os_mkdirs(folder) != MKDIR_ERROR && write_file(path, bytes, image->buffer_view->size)) {
		enum gs_color_format format;
		uint32_t width = 0, height = 0;
		uint8_t *pixels = gs_create_texture_file_data(path, &format, &width, &height);
		const bool bgr = format == GS_BGRA || format == GS_BGRX;
		if (pixels && (bgr || format == GS_RGBA) && width <= IMAGE_MAX_SIDE && height <= IMAGE_MAX_SIDE) {
			const size_t size = (size_t)width * height * 4;
			for (size_t i = 0; bgr && i < size; i += 4) {
				const uint8_t blue = pixels[i];
				pixels[i] = pixels[i + 2];
				pixels[i + 2] = blue;
				if (format == GS_BGRX)
					pixels[i + 3] = 255;
			}
			out = malloc(size); // como las de stb_image, que se liberan con free
			if (out)
				memcpy(out, pixels, size);
			*w = (int)width;
			*h = (int)height;
		}
		bfree(pixels);
	}
	if (path)
		os_unlink(path);
	bfree(path);
	bfree(folder);
	dstr_free(&name);
	return out;
}

static uint8_t *decode(const cgltf_image *image, int *w, int *h)
{
	const uint8_t *bytes = image->buffer_view ? cgltf_buffer_view_data(image->buffer_view) : NULL;
	uint8_t *pixels = NULL;
	int channels;
	if (bytes && image->buffer_view->size <= INT32_MAX) {
		pixels = stbi_load_from_memory(bytes, (int)image->buffer_view->size, w, h, &channels, 4);
		if (!pixels)
			pixels = decode_with_obs(image, bytes, w, h);
	}
	if (!pixels)
		obs_log(LOG_WARNING, "could not read a texture of the model%s",
			bytes ? "" : ": it is not inside the file");
	return pixels;
}

static const cgltf_image *view_image(const cgltf_texture_view *view)
{
	const cgltf_texture *texture = view ? view->texture : NULL;
	return !texture ? NULL : texture->image ? texture->image : texture->webp_image;
}
/* La sombra de los rincones casi siempre viene en el canal rojo de la misma imagen que la rugosidad y el
 * metal. Si viene aparte, se copia ahí para leer una sola textura. */
static void merge_occlusion(uint8_t *data, int w, int h, const cgltf_texture_view *view, bool same)
{
	const cgltf_image *image = view_image(view);
	int ow = w, oh = h;
	uint8_t *occlusion = image && !same ? decode(image, &ow, &oh) : NULL;
	const float strength = image && (same || occlusion) ? view->scale : 0.0f;
	const uint8_t *from = occlusion ? occlusion : data;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const size_t sx = (size_t)x * (size_t)ow / (size_t)w, sy = (size_t)y * (size_t)oh / (size_t)h;
			const float red = from[(sy * (size_t)ow + sx) * 4];
			uint8_t *out = data + ((size_t)y * (size_t)w + (size_t)x) * 4;
			*out = (uint8_t)(255.0f + strength * (red - 255.0f) + 0.5f);
		}
	}
	stbi_image_free(occlusion);
}

static int add_texture(struct glb *glb, const cgltf_texture_view *view, enum image_kind kind,
		       const cgltf_texture_view *occlusion)
{
	const cgltf_image *image = view_image(view), *shade = view_image(occlusion);
	if (!image && !shade)
		return -1;
	for (size_t i = 0; i < glb->textures.num; i++) {
		const struct glb_texture *t = &glb->textures.array[i];
		if (t->image == image && t->occlusion == shade && t->kind == kind)
			return (int)i;
	}

	int w = 0, h = 0;
	uint8_t *pixels = decode(image ? image : shade, &w, &h);
	if (!pixels)
		return -1;
	if (!image) // solo hay sombra: rugosidad y metal quedan en lo que diga el material
		for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
			pixels[i * 4 + 1] = pixels[i * 4 + 2] = 255;
	if (kind == IMAGE_DATA && occlusion)
		merge_occlusion(pixels, w, h, occlusion, !image || image == shade);

	struct glb_texture *t = da_push_back_new(glb->textures);
	t->image = image;
	t->occlusion = shade;
	t->kind = kind;
	image_build(&t->pixels, pixels, (uint32_t)w, (uint32_t)h, GS_RGBA, kind, MAX_TEXTURE_SIDE);
	stbi_image_free(pixels);
	return (int)glb->textures.num - 1;
}

/* ---- materiales ---- */

static const cgltf_texture_view *base_view(const cgltf_material *m)
{
	if (m && m->has_pbr_specular_glossiness && !m->has_pbr_metallic_roughness)
		return &m->pbr_specular_glossiness.diffuse_texture;
	return m ? &m->pbr_metallic_roughness.base_color_texture : NULL;
}

static void read_material(struct glb *glb, struct material *out, const cgltf_material *m)
{
	vec4_set(&out->base, 1.0f, 1.0f, 1.0f, 1.0f);
	out->metallic = out->roughness = out->normal_scale = 1.0f;
	out->base_map = out->data_map = out->normal_map = out->glow_map = -1;
	if (!m)
		return;

	const cgltf_float *base = m->pbr_metallic_roughness.base_color_factor;
	const cgltf_texture_view *data = &m->pbr_metallic_roughness.metallic_roughness_texture;
	if (m->has_pbr_specular_glossiness && !m->has_pbr_metallic_roughness) {
		// El formato anterior: se aproxima como material sin metal
		base = m->pbr_specular_glossiness.diffuse_factor;
		data = NULL;
		out->metallic = 0.0f;
		out->roughness = 1.0f - m->pbr_specular_glossiness.glossiness_factor;
	} else if (m->has_pbr_metallic_roughness) {
		out->metallic = m->pbr_metallic_roughness.metallic_factor;
		out->roughness = m->pbr_metallic_roughness.roughness_factor;
	}
	if (m->has_pbr_specular_glossiness || m->has_pbr_metallic_roughness)
		vec4_set(&out->base, base[0], base[1], base[2], base[3]);

	const float glow = m->has_emissive_strength ? m->emissive_strength.emissive_strength : 1.0f;
	vec3_set(&out->emissive, m->emissive_factor[0] * glow, m->emissive_factor[1] * glow,
		 m->emissive_factor[2] * glow);
	out->two_sided = m->double_sided;
	out->unlit = m->unlit;
	out->cutoff = m->alpha_cutoff;
	out->alpha = m->alpha_mode == cgltf_alpha_mode_mask    ? ALPHA_CUT
		     : m->alpha_mode == cgltf_alpha_mode_blend ? ALPHA_BLEND
							       : ALPHA_SOLID;

	if (m->has_transmission && m->transmission.transmission_factor > 0.0f) {
		out->clear = fminf(m->transmission.transmission_factor, 1.0f);
		out->alpha = ALPHA_BLEND; // para que se dibuje después de lo sólido
	}

	out->base_map = add_texture(glb, base_view(m), IMAGE_COLOR, NULL);
	out->data_map = add_texture(glb, data, IMAGE_DATA, &m->occlusion_texture);
	out->normal_map = add_texture(glb, &m->normal_texture, IMAGE_DATA, NULL);
	if (out->normal_map >= 0)
		out->normal_scale = m->normal_texture.scale;
	out->glow_map = add_texture(glb, &m->emissive_texture, IMAGE_COLOR, NULL);
}

/* ---- geometría ---- */

// Matrices de glTF: por columnas
static struct vec3 transform(const float m[16], const float v[3], float w)
{
	struct vec3 out;
	vec3_set(&out, m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12] * w,
		 m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13] * w,
		 m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14] * w);
	return out;
}

static void multiply(float out[16], const float a[16], const float b[16])
{
	for (int c = 0; c < 4; c++)
		for (int r = 0; r < 4; r++)
			out[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] +
					 a[12 + r] * b[c * 4 + 3];
}

/* Las normales giran con la matriz de cofactores: aguanta escalas distintas por eje y piezas en espejo */
static struct vec3 transform_normal(const float m[16], const float n[3])
{
	const struct vec3 x = {{{m[0], m[1], m[2], 0.0f}}}, y = {{{m[4], m[5], m[6], 0.0f}}};
	const struct vec3 z = {{{m[8], m[9], m[10], 0.0f}}};
	struct vec3 yz, zx, xy, out;
	vec3_cross(&yz, &y, &z);
	vec3_cross(&zx, &z, &x);
	vec3_cross(&xy, &x, &y);
	const float side = vec3_dot(&x, &yz) < 0.0f ? -1.0f : 1.0f;
	vec3_set(&out, (yz.x * n[0] + zx.x * n[1] + xy.x * n[2]) * side,
		 (yz.y * n[0] + zx.y * n[1] + xy.y * n[2]) * side, (yz.z * n[0] + zx.z * n[1] + xy.z * n[2]) * side);
	vec3_norm(&out, &out);
	return out;
}

static float *unpack(const cgltf_accessor *accessor, size_t count, size_t components)
{
	if (!accessor || accessor->count != count || cgltf_num_components(accessor->type) != components)
		return NULL;
	float *out = bmalloc(sizeof(float) * count * components);
	if (cgltf_accessor_unpack_floats(accessor, out, count * components) == count * components)
		return out;
	bfree(out);
	return NULL;
}

/* Una matriz por hueso, en la postura con la que viene el archivo */
static float *joint_matrices(const cgltf_skin *skin)
{
	const size_t count = skin->joints_count;
	float *inverse = unpack(skin->inverse_bind_matrices, count, 16);
	float *out = bmalloc(sizeof(float) * 16 * count);
	for (size_t i = 0; i < count; i++) {
		float world[16];
		cgltf_node_transform_world(skin->joints[i], world);
		if (inverse)
			multiply(out + i * 16, world, inverse + i * 16);
		else
			memcpy(out + i * 16, world, sizeof(world));
	}
	bfree(inverse);
	return out;
}

static void blend_joints(float out[16], const float *joints, size_t joint_count, const float index[4],
			 const float weight[4])
{
	memset(out, 0, sizeof(float) * 16);
	for (int k = 0; k < 4; k++) {
		if (weight[k] <= 0.0f || !(index[k] >= 0.0f && index[k] < (float)joint_count))
			continue;
		const float *m = joints + (size_t)index[k] * 16;
		for (int i = 0; i < 16; i++)
			out[i] += m[i] * weight[k];
	}
}

static uint32_t pack_color(const float *c, size_t components)
{
	uint32_t out = 0;
	for (size_t i = 0; i < 4; i++) {
		const float v = i < components ? fminf(fmaxf(c[i], 0.0f), 1.0f) : 1.0f;
		out |= (uint32_t)(v * 255.0f + 0.5f) << (i * 8);
	}
	return out;
}

static struct vec2 place_uv(const cgltf_texture_view *view, const float uv[2])
{
	struct vec2 out = {{{uv[0], uv[1]}}};
	if (view && view->has_transform) {
		const cgltf_texture_transform *t = &view->transform;
		const float c = cosf(t->rotation), s = sinf(t->rotation);
		const float x = uv[0] * t->scale[0], y = uv[1] * t->scale[1];
		vec2_set(&out, c * x + s * y + t->offset[0], -s * x + c * y + t->offset[1]);
	}
	return out;
}

static void add_vertex(struct glb_part *part, const struct vec3 *point, const struct vec3 *normal,
		       const struct vec2 *uv, uint32_t color)
{
	da_push_back(part->points, point);
	da_push_back(part->normals, normal);
	da_push_back(part->uvs, uv);
	da_push_back(part->colors, &color);
}

static void add_primitive(struct glb_part *part, const cgltf_node *node, const cgltf_primitive *prim)
{
	const cgltf_accessor *position = cgltf_find_accessor(prim, cgltf_attribute_type_position, 0);
	const size_t count = position ? position->count : 0;
	float *points = unpack(position, count, 3);
	if (!points || prim->type != cgltf_primitive_type_triangles || count > UINT32_MAX / 2) {
		bfree(points);
		return;
	}

	const cgltf_texture_view *view = base_view(prim->material);
	const int uv_set = !view                                                 ? 0
			   : view->has_transform && view->transform.has_texcoord ? view->transform.texcoord
										 : view->texcoord;
	const cgltf_accessor *tint = cgltf_find_accessor(prim, cgltf_attribute_type_color, 0);
	const size_t tint_size = tint ? cgltf_num_components(tint->type) : 0;
	float *normals = unpack(cgltf_find_accessor(prim, cgltf_attribute_type_normal, 0), count, 3);
	float *uvs = unpack(cgltf_find_accessor(prim, cgltf_attribute_type_texcoord, uv_set), count, 2);
	float *colors = unpack(tint, count, tint_size);
	float *bones = NULL, *weights = NULL, *joints = NULL;
	if (node->skin) {
		bones = unpack(cgltf_find_accessor(prim, cgltf_attribute_type_joints, 0), count, 4);
		weights = unpack(cgltf_find_accessor(prim, cgltf_attribute_type_weights, 0), count, 4);
		if (bones && weights)
			joints = joint_matrices(node->skin);
	}

	float world[16];
	cgltf_node_transform_world(node, world);
	const size_t n = (prim->indices ? prim->indices->count : count) / 3 * 3;
	const uint32_t first = (uint32_t)part->points.num;
	struct vec3 *placed = bmalloc(sizeof(struct vec3) * count);
	for (size_t i = 0; i < count; i++) {
		float blended[16];
		if (joints)
			blend_joints(blended, joints, node->skin->joints_count, bones + i * 4, weights + i * 4);
		const float *m = joints ? blended : world;
		placed[i] = transform(m, points + i * 3, 1.0f);
		if (!normals)
			continue;
		const struct vec3 normal = transform_normal(m, normals + i * 3);
		const float zero[2] = {0.0f, 0.0f};
		const struct vec2 uv = place_uv(view, uvs ? uvs + i * 2 : zero);
		add_vertex(part, &placed[i], &normal, &uv,
			   colors ? pack_color(colors + i * tint_size, tint_size) : UINT32_MAX);
	}

	for (size_t i = 0; i < n; i += 3) {
		size_t corner[3];
		for (size_t k = 0; k < 3; k++)
			corner[k] = prim->indices ? cgltf_accessor_read_index(prim->indices, i + k) : i + k;
		if (corner[0] >= count || corner[1] >= count || corner[2] >= count)
			continue;
		struct vec3 flat;
		if (!normals) { // sin normales, glTF pide caras planas: cada triángulo lleva sus propias esquinas
			struct vec3 a, b;
			vec3_sub(&a, &placed[corner[1]], &placed[corner[0]]);
			vec3_sub(&b, &placed[corner[2]], &placed[corner[0]]);
			vec3_cross(&flat, &a, &b);
			vec3_norm(&flat, &flat);
		}
		for (size_t k = 0; k < 3; k++) {
			uint32_t index = first + (uint32_t)corner[k];
			if (!normals) {
				const float zero[2] = {0.0f, 0.0f};
				const struct vec2 uv = place_uv(view, uvs ? uvs + corner[k] * 2 : zero);
				index = (uint32_t)part->points.num;
				add_vertex(part, &placed[corner[k]], &flat, &uv,
					   colors ? pack_color(colors + corner[k] * tint_size, tint_size) : UINT32_MAX);
			}
			da_push_back(part->indices, &index);
		}
	}

	bfree(placed);
	bfree(joints);
	bfree(weights);
	bfree(bones);
	bfree(colors);
	bfree(uvs);
	bfree(normals);
	bfree(points);
}

/* Centra el modelo y lo escala para que quepa en una esfera de radio 1: así nunca se sale al girar */
static bool fit(struct glb *glb)
{
	struct vec3 low, high, center;
	vec3_set(&low, INFINITY, INFINITY, INFINITY);
	vec3_set(&high, -INFINITY, -INFINITY, -INFINITY);
	for (size_t p = 0; p < glb->parts.num; p++) {
		const struct glb_part *part = &glb->parts.array[p];
		for (size_t i = 0; i < part->points.num; i++) {
			vec3_min(&low, &low, &part->points.array[i]);
			vec3_max(&high, &high, &part->points.array[i]);
		}
	}
	vec3_add(&center, &low, &high);
	vec3_mulf(&center, &center, 0.5f);

	float radius = 0.0f;
	for (size_t p = 0; p < glb->parts.num; p++) {
		const struct glb_part *part = &glb->parts.array[p];
		for (size_t i = 0; i < part->points.num; i++)
			radius = fmaxf(radius, vec3_dist(&center, &part->points.array[i]));
	}
	if (!(radius > 0.0f) || !isfinite(radius))
		return false;

	for (size_t p = 0; p < glb->parts.num; p++) {
		struct glb_part *part = &glb->parts.array[p];
		vec3_zero(&part->center);
		for (size_t i = 0; i < part->points.num; i++) {
			struct vec3 *point = &part->points.array[i];
			vec3_sub(point, point, &center);
			vec3_mulf(point, point, 1.0f / radius);
			point->w = 0.0f;
			vec3_add(&part->center, &part->center, point);
		}
		vec3_divf(&part->center, &part->center, (float)part->points.num);
	}
	return true;
}

/* ---- archivo ---- */

static bool in_scene(const cgltf_data *data, const cgltf_node *node)
{
	const cgltf_scene *scene = data->scene ? data->scene : data->scenes_count ? data->scenes : NULL;
	if (!scene)
		return true;
	while (node->parent)
		node = node->parent;
	for (size_t i = 0; i < scene->nodes_count; i++)
		if (scene->nodes[i] == node)
			return true;
	return false;
}

static bool needs_decompression(const cgltf_data *data)
{
	for (size_t i = 0; i < data->extensions_required_count; i++) {
		const char *name = data->extensions_required[i];
		if (strcmp(name, "KHR_draco_mesh_compression") == 0 || strstr(name, "meshopt_compression"))
			return true;
	}
	return false;
}

static void free_part(struct glb_part *part)
{
	da_free(part->points);
	da_free(part->normals);
	da_free(part->uvs);
	da_free(part->colors);
	da_free(part->indices);
}

static enum glb_error read_model(struct glb *glb, const cgltf_data *data, const volatile bool *cancel)
{
	da_resize(glb->parts, data->materials_count + 1);
	for (size_t i = 0; i < data->nodes_count; i++) {
		const cgltf_node *node = &data->nodes[i];
		if (!node->mesh || !in_scene(data, node))
			continue;
		for (size_t k = 0; k < node->mesh->primitives_count && !os_atomic_load_bool(cancel); k++) {
			const cgltf_primitive *prim = &node->mesh->primitives[k];
			const size_t material = prim->material ? cgltf_material_index(data, prim->material) + 1 : 0;
			add_primitive(&glb->parts.array[material], node, prim);
		}
	}

	for (size_t i = data->materials_count + 1; i-- > 0;) {
		struct glb_part *part = &glb->parts.array[i];
		if (part->indices.num == 0) {
			free_part(part);
			da_erase(glb->parts, i);
			continue;
		}
		glb->triangles += part->indices.num / 3;
		if (!os_atomic_load_bool(cancel))
			read_material(glb, &part->material, i ? &data->materials[i - 1] : NULL);
	}
	return glb->parts.num && fit(glb) ? GLB_OK : GLB_EMPTY;
}

static uint8_t *read_file(const char *path, size_t *size)
{
	FILE *file = os_fopen(path, "rb");
	const int64_t length = file ? os_fgetsize(file) : 0;
	uint8_t *bytes = length > 0 ? bmalloc((size_t)length) : NULL;
	if (bytes && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
		bfree(bytes);
		bytes = NULL;
	}
	if (file)
		fclose(file);
	*size = (size_t)length;
	return bytes;
}

struct glb *glb_load(const char *path, const volatile bool *cancel)
{
	const uint64_t start = os_gettime_ns();
	struct glb *glb = bzalloc(sizeof(*glb));
	glb->error = GLB_UNREADABLE;

	const cgltf_options options = {.type = cgltf_file_type_glb};
	cgltf_data *data = NULL;
	size_t size;
	uint8_t *bytes = read_file(path, &size);
	if (bytes && cgltf_parse(&options, bytes, size, &data) == cgltf_result_success) {
		if (needs_decompression(data))
			glb->error = GLB_COMPRESSED;
		else if (cgltf_load_buffers(&options, data, NULL) == cgltf_result_success &&
			 cgltf_validate(data) == cgltf_result_success)
			glb->error = read_model(glb, data, cancel);
	}
	cgltf_free(data);
	bfree(bytes);

	if (os_atomic_load_bool(cancel)) {
		glb_free(glb);
		return NULL;
	}
	if (glb->error == GLB_OK)
		obs_log(LOG_INFO, "model '%s': %zu triangles, %zu materials, %zu textures, %.2f s", path,
			glb->triangles, glb->parts.num, glb->textures.num, (double)(os_gettime_ns() - start) / 1e9);
	else
		obs_log(LOG_WARNING, "could not use model '%s': %s", path,
			glb->error == GLB_COMPRESSED ? "its geometry is compressed (Draco or meshopt)"
			: glb->error == GLB_EMPTY    ? "it has no triangles"
						     : "it is not a valid .glb file");
	return glb;
}

/* ---- tarjeta de video ---- */

static void upload_mesh(struct glb_part *part)
{
	struct gs_vb_data *vb = gs_vbdata_create();
	vb->num = part->points.num;
	vb->points = part->points.array;
	vb->normals = part->normals.array;
	vb->colors = part->colors.array;
	vb->num_tex = 1;
	vb->tvarray = bzalloc(sizeof(struct gs_tvertarray));
	vb->tvarray[0].width = 2;
	vb->tvarray[0].array = part->uvs.array;

	// libobs se queda con los datos y los libera
	part->mesh.vertices = gs_vertexbuffer_create(vb, 0);
	part->mesh.indices = gs_indexbuffer_create(GS_UNSIGNED_LONG, part->indices.array, part->indices.num, 0);
	da_init(part->points);
	da_init(part->normals);
	da_init(part->uvs);
	da_init(part->colors);
	da_init(part->indices);
}

static gs_texture_t *one_pixel(uint32_t color)
{
	const uint8_t *data = (const uint8_t *)&color;
	return gs_texture_create(1, 1, GS_RGBA, 1, &data, 0);
}

bool glb_upload(struct glb *glb)
{
	if (!glb->white) {
		glb->white = one_pixel(0xFFFFFFFF);
		glb->flat = one_pixel(0xFFFF8080);
		for (size_t i = 0; i < glb->parts.num; i++)
			upload_mesh(&glb->parts.array[i]);
	}
	size_t sent = 0;
	while (glb->uploaded < glb->textures.num && sent < UPLOAD_PER_FRAME) {
		struct glb_texture *t = &glb->textures.array[glb->uploaded++];
		t->texture = image_upload(&t->pixels);
		sent += image_bytes(&t->pixels);
	}
	return glb->uploaded == glb->textures.num;
}

void glb_release_textures(struct glb *glb)
{
	for (size_t i = 0; i < glb->textures.num; i++) {
		gs_texture_destroy(glb->textures.array[i].texture);
		glb->textures.array[i].texture = NULL;
	}
	glb->uploaded = 0;
}

void glb_free(struct glb *glb)
{
	if (!glb)
		return;
	obs_enter_graphics();
	glb_release_textures(glb);
	gs_texture_destroy(glb->white);
	gs_texture_destroy(glb->flat);
	for (size_t i = 0; i < glb->parts.num; i++) {
		mesh_free(&glb->parts.array[i].mesh);
		free_part(&glb->parts.array[i]);
	}
	obs_leave_graphics();
	for (size_t i = 0; i < glb->textures.num; i++)
		image_free(&glb->textures.array[i].pixels);
	da_free(glb->parts);
	da_free(glb->textures);
	bfree(glb);
}

/* ---- dibujo ---- */

static void set_map(const struct glb *glb, gs_effect_t *e, const char *name, int index, gs_texture_t *none)
{
	gs_eparam_t *param = gs_effect_get_param_by_name(e, name);
	const struct glb_texture *t = index >= 0 ? &glb->textures.array[index] : NULL;
	gs_texture_t *texture = t && t->texture ? t->texture : none;
	if (t && t->kind == IMAGE_COLOR)
		gs_effect_set_texture_srgb(param, texture);
	else
		gs_effect_set_texture(param, texture);
}

static void set_material(const struct glb *glb, gs_effect_t *e, const struct material *m)
{
	struct vec4 surface, mode;
	vec4_set(&surface, m->metallic, m->roughness, m->normal_scale, m->unlit ? 1.0f : 0.0f);
	vec4_set(&mode, m->alpha == ALPHA_CUT ? m->cutoff : -1.0f, m->alpha == ALPHA_BLEND ? 1.0f : 0.0f,
		 m->two_sided ? 1.0f : 0.0f, m->clear);
	gs_effect_set_vec4(gs_effect_get_param_by_name(e, "base_color"), &m->base);
	gs_effect_set_vec3(gs_effect_get_param_by_name(e, "emissive"), &m->emissive);
	gs_effect_set_vec4(gs_effect_get_param_by_name(e, "surface"), &surface);
	gs_effect_set_vec4(gs_effect_get_param_by_name(e, "mode"), &mode);
	set_map(glb, e, "base_map", m->base_map, glb->white);
	set_map(glb, e, "data_map", m->data_map, glb->white);
	set_map(glb, e, "normal_map", m->normal_map, glb->flat);
	set_map(glb, e, "glow_map", m->glow_map, glb->white);
}

struct draw_order {
	const struct glb_part *part;
	float depth;
};

/* Primero lo sólido; luego lo transparente, de atrás hacia adelante */
static int compare_order(const void *a, const void *b)
{
	const struct draw_order *x = a, *y = b;
	const int bx = x->part->material.alpha == ALPHA_BLEND, by = y->part->material.alpha == ALPHA_BLEND;
	if (bx != by)
		return bx - by;
	return x->depth < y->depth ? -1 : x->depth > y->depth;
}

void glb_draw(struct glb *glb, gs_effect_t *effect, const float axes[3][3])
{
	struct draw_order *order = bmalloc(sizeof(*order) * glb->parts.num);
	for (size_t i = 0; i < glb->parts.num; i++) {
		const struct vec3 *c = &glb->parts.array[i].center;
		order[i].part = &glb->parts.array[i];
		order[i].depth = c->x * axes[0][2] + c->y * axes[1][2] + c->z * axes[2][2];
	}
	qsort(order, glb->parts.num, sizeof(*order), compare_order);

	gs_technique_t *technique = gs_effect_get_technique(effect, "Model");
	set_material(glb, effect, &order[0].part->material);
	gs_technique_begin(technique);
	gs_technique_begin_pass(technique, 0);
	for (size_t i = 0; i < glb->parts.num; i++) {
		if (i) {
			set_material(glb, effect, &order[i].part->material);
			gs_effect_update_params(effect);
		}
		mesh_draw(&order[i].part->mesh);
	}
	gs_technique_end_pass(technique);
	gs_technique_end(technique);
	bfree(order);
}
