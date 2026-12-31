/*
 * Lo que se usa de stb_image: solo los formatos que admite glTF, y siempre desde memoria.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 16384
