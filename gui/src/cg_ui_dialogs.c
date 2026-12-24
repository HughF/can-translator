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
 * cg_ui_dialogs.c - the file browser and the yes/no question
 *
 * SDL2 has no native file dialog, and pulling in a toolkit for one would
 * break the SDL-only build, so the browser is drawn here: a folder, its
 * folders and the files of the kind wanted, and a name.
 */
#include "cg_ui.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

typedef enum { DLG_R_NONE, DLG_R_CANCEL, DLG_R_OK, DLG_R_ALT } DlgResult;

static bool has_ext(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    if (n <= e)
        return false;
    for (size_t i = 0; i < e; i++)
        if (tolower((unsigned char)name[n - e + i]) != tolower((unsigned char)ext[i]))
            return false;
    return true;
}

/* ------------------------------------------------------------------ */
/* Openers                                                             */
/* ------------------------------------------------------------------ */

static void list_dir(CgUi *ui)
{
    ui->n_entries = plat_dir_list(ui->file_dir, ui->entries, FILE_ENTRIES);
    if (ui->n_entries < 0) {
        ui->n_entries = 0;
        snprintf(ui->dlg_error, sizeof ui->dlg_error, "Cannot read %.180s", ui->file_dir);
    } else {
        ui->dlg_error[0] = '\0';
    }
}

void cg_file_dialog(CgUi *ui, const char *title, bool save, const char *ext,
                    const char *initial, CgFileDone done, void *user)
{
    snprintf(ui->dlg_title, sizeof ui->dlg_title, "%s", title);
    ui->file_save = save;
    snprintf(ui->file_ext, sizeof ui->file_ext, "%s", ext ? ext : "");
    ui->file_done = done;
    ui->file_user = user;
    ui->file_name[0] = '\0';

    char dir[PLAT_PATH_MAX];
    snprintf(dir, sizeof dir, "%s", ui->settings.file_dir);
    if (initial && initial[0]) {
        char here[PLAT_PATH_MAX];
        snprintf(here, sizeof here, "%s", initial);
        if (plat_path_parent(here))
            snprintf(dir, sizeof dir, "%s", here);
        if (save)
            snprintf(ui->file_name, sizeof ui->file_name, "%s", plat_path_leaf(initial));
    }
    if (!dir[0] || !plat_is_dir(dir)) {
        if (!plat_documents_dir(dir, sizeof dir))
            snprintf(dir, sizeof dir, ".");
    }
    snprintf(ui->file_dir, sizeof ui->file_dir, "%s", dir);
    list_dir(ui);
    ui->dialog = DLG_FILE;
    ui->redraw = true;
}

void cg_confirm(CgUi *ui, const char *title, const char *text, const char *ok,
                const char *alt, CgConfirmDone done, void *user)
{
    snprintf(ui->dlg_title, sizeof ui->dlg_title, "%s", title);
    snprintf(ui->confirm_text, sizeof ui->confirm_text, "%s", text);
    snprintf(ui->confirm_ok, sizeof ui->confirm_ok, "%s", ok);
    snprintf(ui->confirm_alt, sizeof ui->confirm_alt, "%s", alt ? alt : "");
    ui->confirm_done = done;
    ui->confirm_user = user;
    ui->dlg_error[0] = '\0';
    ui->dlg_measured = DLG_NONE;
    ui->dialog = DLG_CONFIRM;
    ui->redraw = true;
}

/* Close first, so the callback may open another dialog. */
static void answer(CgUi *ui, CgAnswer a)
{
    ui->dialog = DLG_NONE;
    ui->dlg_error[0] = '\0';
    if (ui->confirm_done)
        ui->confirm_done(ui, a, ui->confirm_user);
    ui->redraw = true;
}

void cg_dialog_cancel(CgUi *ui)
{
    if (ui->dialog == DLG_CONFIRM) {
        answer(ui, CG_ANSWER_CANCEL);
        return;
    }
    ui->dialog = DLG_NONE;
    ui->dlg_error[0] = '\0';
}

/* ------------------------------------------------------------------ */
/* Dialog chrome                                                       */
/* ------------------------------------------------------------------ */

static DlgResult dialog_buttons(CgUi *ui, bool can_ok, const char *primary, const char *alt)
{
    struct nk_context *c = ui->ctx;
    DlgResult res = DLG_R_NONE;

    nk_layout_row_template_begin(c, S(ui, BTN_H));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, BTN_W));
    if (alt)
        nk_layout_row_template_push_static(c, S(ui, BTN_W));
    nk_layout_row_template_push_static(c, S(ui, BTN_W));
    nk_layout_row_template_end(c);

    nk_skip(c);
    cg_tip(ui, "Close without doing it. Escape does the same");
    if (nk_button_label(c, "Cancel"))
        res = DLG_R_CANCEL;
    if (alt && nk_button_label(c, alt))
        res = DLG_R_ALT;
    if (!can_ok) nk_widget_disable_begin(c);
    if (cg_primary_button(ui, primary) && can_ok)
        res = DLG_R_OK;
    if (!can_ok) nk_widget_disable_end(c);
    return res;
}

/* ------------------------------------------------------------------ */
/* File browser                                                        */
/* ------------------------------------------------------------------ */

static bool file_commit(CgUi *ui)
{
    if (!ui->file_name[0]) {
        snprintf(ui->dlg_error, sizeof ui->dlg_error, "Give a file name.");
        return false;
    }
    char name[280];
    snprintf(name, sizeof name, "%s", ui->file_name);
    if (ui->file_save && ui->file_ext[0] && !has_ext(name, ui->file_ext))
        strncat(name, ui->file_ext, sizeof name - strlen(name) - 1);

    char path[PLAT_PATH_MAX];
    if (!plat_path_join(path, sizeof path, ui->file_dir, name)) {
        snprintf(ui->dlg_error, sizeof ui->dlg_error, "That path is too long.");
        return false;
    }
    if (!ui->file_save && !plat_file_exists(path)) {
        snprintf(ui->dlg_error, sizeof ui->dlg_error, "No such file.");
        return false;
    }

    /* Close first, so the callback may open another dialog. */
    ui->dialog = DLG_NONE;
    ui->dlg_error[0] = '\0';
    if (ui->file_done && !ui->file_done(ui, path, ui->file_user)) {
        ui->dialog = DLG_FILE;
        return false;
    }
    snprintf(ui->settings.file_dir, sizeof ui->settings.file_dir, "%s", ui->file_dir);
    ui->redraw = true;
    return true;
}

static void file_body(CgUi *ui)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const char *ext = ui->file_ext;

    nk_layout_row_template_begin(c, S(ui, ROW_H));
    nk_layout_row_template_push_static(c, S(ui, 60));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 60));
    nk_layout_row_template_end(c);
    nk_label_colored(c, "Folder", NK_TEXT_LEFT, t->text_dim);
    cg_tip(ui, "Type a folder and press Enter");
    nk_flags f = nk_edit_string_zero_terminated(c, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER,
                                                ui->file_dir, sizeof ui->file_dir,
                                                nk_filter_default);
    if (f & NK_EDIT_COMMITED)
        list_dir(ui);
    cg_tip(ui, "Up one folder");
    if (nk_button_label(c, "Up") && plat_path_parent(ui->file_dir))
        list_dir(ui);

    cg_section(ui, "In this folder");
    nk_layout_row_dynamic(c, S(ui, 250), 1);
    if (nk_group_begin(c, "files", NK_WINDOW_BORDER)) {
        int shown = 0;
        for (int i = 0; i < ui->n_entries; i++) {
            PlatDirEntry *e = &ui->entries[i];
            if (!e->is_dir && ext[0] && !has_ext(e->name, ext))
                continue;
            shown++;
            nk_layout_row_dynamic(c, S(ui, 22), 1);
            char lab[300];
            snprintf(lab, sizeof lab, "%s%s", e->name, e->is_dir ? "/" : "");
            nk_bool on = !e->is_dir && strcmp(e->name, ui->file_name) == 0;
            if (nk_selectable_label(c, lab, NK_TEXT_LEFT, &on)) {
                if (e->is_dir) {
                    char next[PLAT_PATH_MAX];
                    if (plat_path_join(next, sizeof next, ui->file_dir, e->name)) {
                        snprintf(ui->file_dir, sizeof ui->file_dir, "%s", next);
                        list_dir(ui);
                    }
                    break;              /* the list just changed under us */
                }
                snprintf(ui->file_name, sizeof ui->file_name, "%s", e->name);
            }
        }
        if (!shown) {
            nk_layout_row_dynamic(c, S(ui, 22), 1);
            char none[80];
            snprintf(none, sizeof none, "No folders or %s files here.", ext);
            nk_label_colored(c, ext[0] ? none : "This folder is empty.", NK_TEXT_LEFT,
                             t->text_faint);
        }
        nk_group_end(c);
    }

    nk_layout_row_template_begin(c, S(ui, ROW_H));
    nk_layout_row_template_push_static(c, S(ui, 60));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_end(c);
    nk_label_colored(c, "Name", NK_TEXT_LEFT, t->text_dim);
    cg_tip(ui, ui->file_save ? "The name to save as" : "The file to open");
    f = nk_edit_string_zero_terminated(c, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, ui->file_name,
                                       sizeof ui->file_name, nk_filter_default);
    if (f & NK_EDIT_COMMITED)
        file_commit(ui);
}

/* ------------------------------------------------------------------ */
/* Confirm                                                             */
/* ------------------------------------------------------------------ */

static void confirm_body(CgUi *ui)
{
    cg_label_wrap(ui, ui->confirm_text, ui->theme->text);
}

/* ------------------------------------------------------------------ */
/* Frame                                                               */
/* ------------------------------------------------------------------ */

static struct nk_vec2 dialog_size(CgDialog d)
{
    switch (d) {
    case DLG_FILE:    return nk_vec2(640, 600);
    case DLG_CONFIRM: return nk_vec2(480, 200);
    default:          return nk_vec2(500, 300);
    }
}

void cg_draw_dialog(CgUi *ui, int w, int h)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    ui->tip_text[0] = '\0';

    nk_style_push_style_item(c, &c->style.window.fixed_background, nk_style_item_color(t->scrim));
    if (nk_begin(c, "scrim", nk_rect(0, 0, (float)w, (float)h),
                 NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_NO_INPUT)) {}
    nk_end(c);
    nk_style_pop_style_item(c);

    struct nk_vec2 sz = dialog_size(ui->dialog);
    float dw = S(ui, sz.x), dh = S(ui, sz.y);
    bool autosize = ui->dialog == DLG_CONFIRM;
    if (autosize && ui->dlg_measured == ui->dialog && ui->dlg_natural_h > 0.0f)
        dh = ui->dlg_natural_h;
    if (dw > w - S(ui, 40)) dw = w - S(ui, 40);
    if (dh > h - S(ui, 40)) dh = h - S(ui, 40);
    struct nk_rect r = nk_rect((w - dw) / 2, (h - dh) / 2, dw, dh);

    nk_style_push_float(c, &c->style.window.border, 1.0f);
    nk_style_push_color(c, &c->style.window.border_color, t->border);
    nk_style_push_style_item(c, &c->style.window.fixed_background, nk_style_item_color(t->panel));

    /* Each dialog is its own window name, so one closing and another opening
     * in the same frame cannot inherit its position or scroll. */
    char name[32];
    snprintf(name, sizeof name, "dialog%d", (int)ui->dialog);
    nk_window_set_bounds(c, name, r);

    CgDialog showing = ui->dialog;
    if (nk_begin_titled(c, name, ui->dlg_title, r,
                        NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_CLOSABLE |
                        NK_WINDOW_NO_SCROLLBAR)) {
        nk_window_set_focus(c, name);

        float spacing = c->style.window.spacing.y;
        float pad_y = c->style.window.padding.y;
        struct nk_rect region = nk_window_get_content_region(c);
        float err_h = ui->dlg_error[0]
            ? cg_wrap_height(ui, ui->dlg_error, region.w - c->style.window.padding.x * 2.0f
                                                - S(ui, 8)) + S(ui, 2)
            : 0.0f;
        float msg_h = ui->dlg_error[0] ? err_h + spacing : 0.0f;
        float below = S(ui, BTN_H) + spacing + msg_h + pad_y + S(ui, DLG_BOTTOM_MARGIN);
        float body_h = region.h - below;
        /* An autosized dialog is already as tall as its body; a floor there
         * would push its buttons out of the window. */
        float floor_h = autosize ? 1.0f : S(ui, 60);
        if (body_h < floor_h)
            body_h = floor_h;
        float chrome = nk_window_get_bounds(c).h - region.h;
        float used = 0.0f;

        nk_layout_row_dynamic(c, body_h, 1);
        if (nk_group_begin(c, "dlgbody", autosize ? NK_WINDOW_NO_SCROLLBAR : 0)) {
            struct nk_rect topb = nk_layout_widget_bounds(c);
            switch (showing) {
            case DLG_FILE:    file_body(ui);    break;
            case DLG_CONFIRM: confirm_body(ui); break;
            default: break;
            }
            nk_layout_row_dynamic(c, 0.0f, 1);
            used = nk_layout_widget_bounds(c).y - topb.y - c->style.window.spacing.y;
            nk_group_end(c);
        }
        /* From `below`, not region.h - body_h: after a clamp that difference
         * is short, and feeding it back shrinks the dialog every frame. */
        if (autosize && used > 0.0f) {
            ui->dlg_natural_h = chrome + below + used + c->style.window.group_padding.y * 2.0f;
            ui->dlg_measured = showing;
        }

        if (ui->dlg_error[0]) {
            nk_layout_row_dynamic(c, err_h, 1);
            nk_label_colored_wrap(c, ui->dlg_error, t->alarm);
        }

        if (ui->dialog == showing) {
            DlgResult res;
            switch (showing) {
            case DLG_FILE:
                res = dialog_buttons(ui, ui->file_name[0] != '\0',
                                     ui->file_save ? "Save" : "Open", NULL);
                if (res == DLG_R_CANCEL)
                    cg_dialog_cancel(ui);
                else if (res == DLG_R_OK)
                    file_commit(ui);
                break;
            case DLG_CONFIRM:
                res = dialog_buttons(ui, true, ui->confirm_ok,
                                     ui->confirm_alt[0] ? ui->confirm_alt : NULL);
                if (res != DLG_R_NONE)
                    answer(ui, res == DLG_R_OK ? CG_ANSWER_OK
                               : res == DLG_R_ALT ? CG_ANSWER_ALT : CG_ANSWER_CANCEL);
                break;
            default:
                break;
            }
        }
    } else if (ui->dialog == showing) {
        cg_dialog_cancel(ui);
    }
    nk_end(c);

    nk_style_pop_style_item(c);
    nk_style_pop_color(c);
    nk_style_pop_float(c);

    /* The close box hides the window rather than closing it; a hidden window
     * would stay hidden the next time the same dialog opens. */
    if (ui->dialog != showing)
        nk_window_show(c, name, NK_SHOWN);
}
