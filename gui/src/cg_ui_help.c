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
 * cg_ui_help.c - the Help page: docs/LANGUAGE.md, built into the program
 * (build/gen/cg_help_text.h is made from it by the Makefile).
 */
#include "cg_ui_app.h"

#include <stdlib.h>
#include <string.h>

#include "cg_help_text.h"

#define MAX_BLOCKS 600

void app_help_free(App *a)
{
    free(a->help);
    a->help = NULL;
}

static void code_line(CgUi *ui, const char *text)
{
    struct nk_context *c = ui->ctx;
    struct nk_rect r;
    nk_layout_row_dynamic(c, S(ui, 18), 1);
    if (!nk_widget(&r, c))
        return;
    nk_fill_rect(nk_window_get_canvas(c), r, 0, ui->theme->panel_alt);
    r.x += S(ui, 12);
    r.w -= S(ui, 12);
    ui_mono_at(ui, r, text, ui->theme->text);
}

static void table_row(CgUi *ui, const char *text)
{
    struct nk_context *c = ui->ctx;
    int n = 1;
    for (const char *p = text; *p; p++)
        n += *p == '\t';
    nk_layout_row_dynamic(c, S(ui, 22), n);
    while (n--) {
        const char *e = strchr(text, '\t');
        nk_text(c, text, e ? (int)(e - text) : (int)strlen(text), NK_TEXT_LEFT);
        text = e ? e + 1 : text;
    }
}

void cg_page_help(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    if (!a->help) {
        a->help = calloc(MAX_BLOCKS, sizeof *a->help);
        if (a->help)
            a->nhelp = cg_md_parse((const char *)cg_help_text, a->help, MAX_BLOCKS);
    }
    nk_layout_row_dynamic(c, ui_room(ui, inner, 0), 1);
    if (!nk_group_begin(c, "help", NK_WINDOW_BORDER))
        return;
    if (!a->help) {
        cg_label_wrap(ui, "Out of memory.", t->alarm);
    }
    for (int i = 0; i < a->nhelp; i++) {
        const cg_md_block *b = &a->help[i];
        if (i && a->help[i - 1].kind == CG_MD_CODE && b->kind != CG_MD_CODE &&
            b->kind != CG_MD_H2)
            cg_gap(ui, 2);
        switch (b->kind) {
        case CG_MD_H1:
        case CG_MD_H2:
            if (b->kind == CG_MD_H2)
                cg_gap(ui, 10);
            cg_section(ui, b->text);
            break;
        case CG_MD_CODE:
            /* a block of code is one piece: no gaps between its lines */
            nk_style_push_vec2(c, &c->style.window.spacing,
                               nk_vec2(c->style.window.spacing.x, 0));
            code_line(ui, b->text);
            nk_style_pop_vec2(c);
            break;
        case CG_MD_ROW:
            table_row(ui, b->text);
            break;
        case CG_MD_ITEM: {
            char item[CG_MD_TEXT + 8];
            SDL_snprintf(item, sizeof item, "\xe2\x80\xa2  %s", b->text);
            cg_label_wrap(ui, item, t->text);
            break;
        }
        default:
            cg_label_wrap(ui, b->text, t->text);
            break;
        }
    }
    nk_group_end(c);
}
