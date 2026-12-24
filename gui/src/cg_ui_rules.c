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
 * cg_ui_rules.c - the Rules page: toolbar, editor, snippets, compile result.
 *
 * The editor keeps the keyboard while the page shows. Its own nk_text_edit
 * holds the cursor, so buttons can act where the user was typing.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <string.h>

#define SIDE_W   268.0f
#define STATUS_H  34.0f

/* ---- cursor --------------------------------------------------------- */

static float row_height(const CgUi *ui)
{
    return ui->mono->height + ui->ctx->style.edit.row_padding;
}

static void set_cursor(App *a, size_t chars, bool extend)
{
    int c = (int)chars;
    if (c > a->edit.string.len)
        c = a->edit.string.len;
    if (extend) {
        if (a->edit.select_start == a->edit.select_end)
            a->edit.select_start = a->edit.cursor;
        a->edit.select_end = c;
    } else {
        a->edit.select_start = a->edit.select_end = c;
    }
    a->edit.cursor = c;
    a->edit.has_preferred_x = 0;
    a->follow_cursor = 2;
}

/* Scroll just far enough that the cursor's line is in view. */
static void follow(CgUi *ui)
{
    App *a = app_of(ui);
    int line, col;
    cg_line_col(a->text, (size_t)a->edit.cursor, &line, &col);
    float rh = row_height(ui), y = (float)(line - 1) * rh;
    float view = a->edit_view_h;
    if (y < a->edit.scrollbar.y)
        a->edit.scrollbar.y = y;
    else if (view > rh && y + rh > a->edit.scrollbar.y + view)
        a->edit.scrollbar.y = y + rh - view;
    /* Nuklear scrolls sideways itself for typed keys; for a jump start left */
    float x = (float)(col - 1) * ui_mono_w(ui);
    if (x < a->edit.scrollbar.x)
        a->edit.scrollbar.x = 0;
}

static void go_to_line(CgUi *ui, int line)
{
    App *a = app_of(ui);
    size_t chars = 0;
    cg_doc_line_offset(a->text, line, &chars);
    set_cursor(a, chars, false);
    float rh = row_height(ui);
    float y = (float)(line - 1) * rh - a->edit_view_h / 3.0f;
    a->edit.scrollbar.y = y > 0 ? (float)(int)y : 0;
    a->edit.scrollbar.x = 0;
}

bool cg_key_rules(CgUi *ui, SDL_Keycode key, Uint16 mod)
{
    App *a = app_of(ui);
    bool ctrl = (mod & (KMOD_CTRL | KMOD_GUI)) != 0, shift = (mod & KMOD_SHIFT) != 0;

    if (ctrl && key == SDLK_s) {
        if (shift)
            app_save_as(ui, ACT_NONE);
        else
            app_save(ui, ACT_NONE);
        return true;
    }
    if (ctrl && key == SDLK_o) {
        app_guard(ui, ACT_OPEN);
        return true;
    }
    if (ctrl && key == SDLK_n) {
        app_guard(ui, ACT_NEW);
        return true;
    }

    /* the port field in the top bar has its own Home and End */
    if (nk_window_is_active(ui->ctx, "status"))
        return false;
    size_t at = cg_utf_offset(a->text, (size_t)a->edit.cursor);
    size_t to;
    if (key == SDLK_HOME)
        to = ctrl ? 0 : cg_line_begin(a->text, at);
    else if (key == SDLK_END)
        to = ctrl ? strlen(a->text) : cg_line_end(a->text, at);
    else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
        int line, col;
        cg_line_col(a->text, (size_t)a->edit.cursor, &line, &col);
        int page = (int)(a->edit_view_h / row_height(ui)) - 1;
        line += key == SDLK_PAGEUP ? -page : page;
        to = cg_doc_line_offset(a->text, line < 1 ? 1 : line, NULL);
    } else {
        return false;
    }
    set_cursor(a, cg_utf_count(a->text, to), shift);
    return true;
}

/* ---- snippets ------------------------------------------------------- */

static void insert_snippet(CgUi *ui, int n)
{
    App *a = app_of(ui);
    size_t at = cg_utf_offset(a->text, (size_t)a->edit.cursor);
    if (!app_editor_insert(ui, at, cg_doc_snippet(n)))
        cg_message(ui, true, "Not inserted: the text is full");
}

/* ---- page ----------------------------------------------------------- */

static void toolbar(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    bool idle = a->snap.op == CG_OP_NONE;

    nk_layout_row_template_begin(c, S(ui, BTN_H));
    for (int i = 0; i < 5; i++)
        nk_layout_row_template_push_static(c, S(ui, 76));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 142));
    nk_layout_row_template_push_static(c, S(ui, 172));
    nk_layout_row_template_push_static(c, S(ui, 168));
    nk_layout_row_template_end(c);

    if (ui_button(ui, "New", "Start an empty rule file (Ctrl+N)", true))
        app_guard(ui, ACT_NEW);
    if (ui_button(ui, "Open", "Open a .ctr file (Ctrl+O)", true))
        app_guard(ui, ACT_OPEN);
    if (ui_button(ui, "Save", "Save to the same file (Ctrl+S)", true))
        app_save(ui, ACT_NONE);
    if (ui_button(ui, "Save as", "Save under another name (Ctrl+Shift+S)", true))
        app_save_as(ui, ACT_NONE);
    if (ui_button(ui, "Reload", "Read the file from disk again", a->doc.path[0] != 0))
        app_guard(ui, ACT_RELOAD);
    nk_skip(c);
    cg_tip(ui, "Compile, store in the module and run");
    if (!idle)
        nk_widget_disable_begin(c);
    if (cg_primary_button(ui, "Upload to module") && idle)
        app_upload(ui);
    if (!idle)
        nk_widget_disable_end(c);
    if (ui_button(ui, "Download from module",
                  "Read the module's rule text into the editor", idle)) {
        if (!app_connected(a))
            cg_message(ui, true, "Not downloaded: no module connected");
        else
            app_guard(ui, ACT_DOWNLOAD);
    }
    if (ui_button(ui, "Compare with module",
                  "Is the editor's file what the module holds?", idle))
        app_compare(ui);
}

static void file_row(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    char name[CG_DOC_PATH_MAX + 64], pos[48];
    int line, col;

    nk_layout_row_template_begin(c, S(ui, 20));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 170));
    nk_layout_row_template_end(c);

    snprintf(name, sizeof name, "%s%s", a->doc.path[0] ? a->doc.path : "new file, not saved",
             a->doc.modified ? "  *  modified" : "");
    cg_tip(ui, name);
    /* a long path loses its start, not its file name */
    const char *show = name;
    float room = nk_widget_width(c) - S(ui, 24);
    while (*show && cg_text_width(ui, show, (int)strlen(show)) > room)
        show++;
    char cut[sizeof name + 8];
    snprintf(cut, sizeof cut, "%s%s", show != name ? "..." : "", show);
    ui_label(ui, cut, a->doc.modified ? t->warn : t->text_dim);

    cg_line_col(a->text, (size_t)a->edit.cursor, &line, &col);
    snprintf(pos, sizeof pos, "Line %d, column %d", line, col);
    nk_label_colored(c, pos, NK_TEXT_RIGHT, t->text_dim);
}

static void status_row(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const cg_compiled *cc = a->comp;
    char buf[CG_ERR_MAX + 96];

    nk_layout_row_template_begin(c, S(ui, 28));
    if (!cc->ok)
        nk_layout_row_template_push_static(c, S(ui, 130));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_end(c);

    if (!cc->ok) {
        char lab[40];
        snprintf(lab, sizeof lab, "Go to line %d", cc->error_line);
        if (ui_button(ui, lab, "Put the cursor on the line with the mistake",
                      cc->error_line > 0))
            a->goto_line = cc->error_line;
        cg_tip(ui, cc->error);
        snprintf(buf, sizeof buf, "%s%s", cc->error,
                 a->compile_pending ? "  (checking ...)" : "");
        ui_label(ui, buf, a->compile_pending ? t->text_dim : t->alarm);
    } else {
        snprintf(buf, sizeof buf,
                 "Compiles: %d rule%s, %d variable%s, %u of %u bytes used (%u%%)%s",
                 cc->nrules, cc->nrules == 1 ? "" : "s", cc->nvars,
                 cc->nvars == 1 ? "" : "s", cc->blob_len, cc->blob_limit,
                 (cc->blob_len * 100 + cc->blob_limit - 1) / cc->blob_limit,
                 a->compile_pending ? "  (checking ...)" : "");
        ui_label(ui, buf, a->compile_pending ? t->text_dim : t->ok);
    }
}

void cg_page_rules(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    bool blocked = ui->dialog != DLG_NONE;

    toolbar(ui);
    file_row(ui);

    float h = ui_room(ui, inner, S(ui, STATUS_H));
    nk_layout_row_template_begin(c, h);
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, SIDE_W));
    nk_layout_row_template_end(c);

    a->edit_view_h = h - 2.0f * (c->style.edit.padding.y + c->style.edit.border);
    if (a->goto_line) {
        go_to_line(ui, a->goto_line);
        a->goto_line = 0;
        a->follow_cursor = 0;
        cg_request_redraw(ui);
    } else if (a->follow_cursor > 0) {
        a->follow_cursor--;
        follow(ui);
        cg_request_redraw(ui);
    }

    int cursor = a->edit.cursor;
    nk_style_push_font(c, ui->mono);
    if (!blocked) {
        /* Nuklear gives the keyboard to the window the pointer was last in:
         * after a click on the Rules tab that is the tab bar. Typing should
         * still reach the editor, unless the port field has been clicked. */
        if (!nk_window_is_active(c, "status"))
            c->current->layout->flags &= ~(nk_flags)NK_WINDOW_ROM;
        nk_edit_focus(c, NK_EDIT_ALWAYS_INSERT_MODE);
    }
    nk_edit_buffer(c, blocked ? NK_EDIT_BOX | NK_EDIT_READ_ONLY : NK_EDIT_BOX,
                   &a->edit, nk_filter_default);
    nk_style_pop_font(c);

    a->text[a->edit.string.buffer.allocated] = '\0';
    if (strchr(a->text, '\r')) {            /* pasted from Windows */
        float scroll = a->edit.scrollbar.y;
        size_t at = (size_t)a->edit.cursor;
        uint32_t before = a->text_crc;
        app_editor_set(a);
        a->text_crc = before;
        a->edit.scrollbar.y = scroll;
        set_cursor(a, at, false);
    }
    if (a->edit.cursor > a->edit.string.len)
        a->edit.cursor = a->edit.string.len;
    if (a->edit.cursor != cursor) {
        /* Nuklear moves one row per key; a paste or a click elsewhere needs
         * more. Following only on a change leaves wheel scrolling alone. */
        if (!c->input.mouse.buttons[NK_BUTTON_LEFT].down)
            a->follow_cursor = 1;
        cg_request_redraw(ui);
    }
    app_text_changed(ui);

    if (nk_group_begin(c, "snippets", NK_WINDOW_BORDER)) {
        cg_section(ui, "Insert at the cursor");
        for (int i = 0; i < CG_SNIP_COUNT; i++) {
            nk_layout_row_dynamic(c, S(ui, 28), 1);
            /* its first line, a comment, says what it does */
            char tip[200];
            const char *s = cg_doc_snippet(i);
            if (*s == '#')
                s += 2;
            snprintf(tip, sizeof tip, "%.*s", (int)cg_line_end(s, 0), s);
            cg_tip(ui, tip);
            if (nk_button_label(c, cg_doc_snippet_title(i)))
                insert_snippet(ui, i);
        }
        nk_group_end(c);
    }

    status_row(ui);
}
