/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Hugh Frater
 *
 * This file is part of cantr-gui. cantr-gui is free software: you can
 * redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of
 * the License, or (at your option) any later version. It is distributed in
 * the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
 * implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License in LICENSE for details.
 */
/*
 * nk.h — the single place Nuklear's configuration is defined.
 *
 * Every translation unit that touches Nuklear includes this and nothing
 * else, so the feature macros cannot drift between files — a mismatch there
 * produces struct layouts that differ per object file and crashes that look
 * like memory corruption.
 *
 * NK_IMPLEMENTATION itself is defined only in cg_ui.c.
 */
#ifndef CG_NK_H
#define CG_NK_H

#include <stdbool.h>

#define NK_INCLUDE_FIXED_TYPES
#define NK_INCLUDE_STANDARD_IO
#define NK_INCLUDE_STANDARD_VARARGS
#define NK_INCLUDE_DEFAULT_ALLOCATOR
#define NK_INCLUDE_VERTEX_BUFFER_OUTPUT
#define NK_INCLUDE_FONT_BAKING
#define NK_INCLUDE_DEFAULT_FONT

/*
 * 32-bit vertex indices.
 *
 * Nuklear's default is 16-bit, which caps a frame at 65535 vertices — about
 * 16000 glyphs, or 16000 line segments. A full trace table or a long rule
 * file can reach that, and Nuklear asserts and kills the program inside
 * nk_draw_list_alloc_vertices. Pages should still draw only the rows that
 * are visible.
 *
 * This requires the matching fix in nuklear_sdl_renderer.h, which hard-codes
 * the index size as 2 bytes in its SDL_RenderGeometryRaw call. See the comment
 * there — it is an upstream bug, not a local choice.
 */
#define NK_UINT_DRAW_INDEX

#include "nuklear.h"

#endif /* CG_NK_H */
