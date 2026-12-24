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
 * cg_text.h - text handling the pages need that is not drawing: positions in
 * the editor buffer, the send-frame and voltage fields, and the Markdown the
 * Help page shows. No SDL, no Nuklear; tested by tests/test_text.c.
 */
#ifndef CG_TEXT_H
#define CG_TEXT_H

#include "ctr.h"
#include <stddef.h>
#include <stdint.h>

/* Characters (UTF-8 code points) in the first `bytes` bytes. */
size_t cg_utf_count(const char *s, size_t bytes);
/* Byte offset of character number `chars`; the end of s when past it. */
size_t cg_utf_offset(const char *s, size_t chars);
/* 1-based line and column of character number `chars`. */
void cg_line_col(const char *s, size_t chars, int *line, int *col);
/* Byte offsets of the start and end (before the newline) of the line holding
 * byte offset `at`. */
size_t cg_line_begin(const char *s, size_t at);
size_t cg_line_end(const char *s, size_t at);
/* Removes every carriage return, in place. Returns how many. */
size_t cg_strip_cr(char *s);

/* The send box. `id` is hex (0x optional), `data` hex byte pairs, spaces
 * optional. Fills *f and returns NULL, or says what is wrong. */
const char *cg_parse_frame(int bus, const char *id, int ext, const char *data,
                           ctr_frame *f);
/* "13.8" (volts, 0 to 40) to millivolts. 0 on success. */
int cg_parse_volts(const char *text, int32_t *mv);

enum { CG_MD_H1, CG_MD_H2, CG_MD_PARA, CG_MD_ITEM, CG_MD_CODE, CG_MD_ROW };
#define CG_MD_TEXT 720

typedef struct {
    int  kind;
    char text[CG_MD_TEXT];   /* CG_MD_ROW: cells separated by tabs */
} cg_md_block;

/* Headings, paragraphs, "- " items, ``` code (one block per line) and tables.
 * Inline ` and ** marks are removed outside code. Returns the block count. */
int cg_md_parse(const char *md, cg_md_block *out, int max);

#endif
