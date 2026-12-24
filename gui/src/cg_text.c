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
/* cg_text.c - see cg_text.h */
#include "cg_text.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int starts_char(char c) { return ((unsigned char)c & 0xC0) != 0x80; }

size_t cg_utf_count(const char *s, size_t bytes)
{
    size_t n = 0;
    for (size_t i = 0; i < bytes && s[i]; i++)
        n += starts_char(s[i]);
    return n;
}

size_t cg_utf_offset(const char *s, size_t chars)
{
    size_t i = 0;
    while (s[i] && chars) {
        i++;
        while (s[i] && !starts_char(s[i]))
            i++;
        chars--;
    }
    return i;
}

void cg_line_col(const char *s, size_t chars, int *line, int *col)
{
    int l = 1, c = 1;
    size_t end = cg_utf_offset(s, chars);
    for (size_t i = 0; i < end; i++) {
        if (s[i] == '\n') {
            l++;
            c = 1;
        } else if (starts_char(s[i])) {
            c++;
        }
    }
    *line = l;
    *col = c;
}

size_t cg_line_begin(const char *s, size_t at)
{
    while (at > 0 && s[at - 1] != '\n')
        at--;
    return at;
}

size_t cg_line_end(const char *s, size_t at)
{
    while (s[at] && s[at] != '\n')
        at++;
    return at;
}

size_t cg_strip_cr(char *s)
{
    size_t out = 0, i = 0;
    for (; s[i]; i++)
        if (s[i] != '\r')
            s[out++] = s[i];
    s[out] = '\0';
    return i - out;
}

const char *cg_parse_frame(int bus, const char *id, int ext, const char *data,
                           ctr_frame *f)
{
    memset(f, 0, sizeof *f);
    f->bus = (uint8_t)(bus != 0);
    f->flags = ext ? CTR_FF_EXT : 0;

    while (isspace((unsigned char)*id))
        id++;
    if (id[0] == '0' && (id[1] == 'x' || id[1] == 'X'))
        id += 2;
    if (!*id)
        return "give an ID (hex)";
    uint32_t v = 0;
    for (; isxdigit((unsigned char)*id); id++) {
        int d = isdigit((unsigned char)*id) ? *id - '0'
                                            : tolower((unsigned char)*id) - 'a' + 10;
        if (v > 0x1FFFFFFFu)
            break;
        v = v * 16 + (uint32_t)d;
    }
    while (isspace((unsigned char)*id))
        id++;
    if (*id && !isxdigit((unsigned char)*id))
        return "the ID must be hex";
    if (v > (ext ? 0x1FFFFFFFu : 0x7FFu) || *id)
        return ext ? "a 29-bit ID goes up to 1FFFFFFF"
                   : "an 11-bit ID goes up to 7FF (tick ext for 29-bit)";
    f->id = v;

    for (const char *p = data; *p;) {
        if (isspace((unsigned char)*p)) {
            p++;
            continue;
        }
        if (!isxdigit((unsigned char)p[0]))
            return "data must be hex bytes, such as 11 22 AA";
        if (!isxdigit((unsigned char)p[1]))
            return "each data byte needs two hex digits";
        if (f->dlc == 8)
            return "a frame holds at most 8 bytes";
        char b[3] = { p[0], p[1], 0 };
        f->data[f->dlc++] = (uint8_t)strtoul(b, NULL, 16);
        p += 2;
    }
    return NULL;
}

int cg_parse_volts(const char *text, int32_t *mv)
{
    char *end;
    while (isspace((unsigned char)*text))
        text++;
    if (!*text)
        return -1;
    double v = strtod(text, &end);
    while (isspace((unsigned char)*end) || *end == 'V' || *end == 'v')
        end++;
    if (end == text || *end || !(v >= 0.0 && v <= 40.0))
        return -1;
    *mv = (int32_t)(v * 1000.0 + 0.5);
    return 0;
}

/* ---- Markdown ------------------------------------------------------- */

static void append_plain(char *dst, const char *src, size_t n, int code)
{
    size_t at = strlen(dst);
    for (size_t i = 0; i < n && at + 1 < CG_MD_TEXT; i++) {
        if (!code && src[i] == '`')
            continue;
        if (!code && src[i] == '*' && i + 1 < n && src[i + 1] == '*') {
            i++;
            continue;
        }
        dst[at++] = src[i];
    }
    dst[at] = '\0';
}

static cg_md_block *new_block(cg_md_block *out, int *n, int max, int kind)
{
    if (*n >= max)
        return NULL;
    cg_md_block *b = &out[(*n)++];
    b->kind = kind;
    b->text[0] = '\0';
    return b;
}

int cg_md_parse(const char *md, cg_md_block *out, int max)
{
    int n = 0, in_code = 0;
    cg_md_block *open = NULL;           /* paragraph or item being joined */

    while (*md) {
        const char *nl = strchr(md, '\n');
        size_t len = nl ? (size_t)(nl - md) : strlen(md);
        const char *line = md;
        md += len + (nl != NULL);
        if (len && line[len - 1] == '\r')
            len--;

        if (len >= 3 && !strncmp(line, "```", 3)) {
            in_code = !in_code;
            open = NULL;
            continue;
        }
        if (in_code) {
            cg_md_block *b = new_block(out, &n, max, CG_MD_CODE);
            if (b)
                append_plain(b->text, line, len, 1);
            continue;
        }

        size_t lead = 0;
        while (lead < len && line[lead] == ' ')
            lead++;
        if (lead == len) {
            open = NULL;
            continue;
        }
        if (line[0] == '#') {
            size_t h = 0;
            while (h < len && line[h] == '#')
                h++;
            cg_md_block *b = new_block(out, &n, max, h == 1 ? CG_MD_H1 : CG_MD_H2);
            while (h < len && line[h] == ' ')
                h++;
            if (b)
                append_plain(b->text, line + h, len - h, 0);
            open = NULL;
        } else if (line[0] == '|') {
            open = NULL;
            if (strspn(line, "|-: ") >= len)
                continue;               /* the rule under the header */
            cg_md_block *b = new_block(out, &n, max, CG_MD_ROW);
            if (!b)
                continue;
            size_t i = 1;
            while (i < len) {
                size_t from = i;
                while (i < len && line[i] != '|')
                    i++;
                size_t to = i++;
                while (from < to && line[from] == ' ')
                    from++;
                while (to > from && line[to - 1] == ' ')
                    to--;
                if (b->text[0])
                    append_plain(b->text, "\t", 1, 1);
                append_plain(b->text, line + from, to - from, 0);
            }
        } else if (len >= 2 && line[0] == '-' && line[1] == ' ') {
            open = new_block(out, &n, max, CG_MD_ITEM);
            if (open)
                append_plain(open->text, line + 2, len - 2, 0);
        } else {
            if (!open)
                open = new_block(out, &n, max, CG_MD_PARA);
            if (!open)
                continue;
            if (open->text[0])
                append_plain(open->text, " ", 1, 1);
            append_plain(open->text, line + lead, len - lead, 0);
        }
    }
    return n;
}
