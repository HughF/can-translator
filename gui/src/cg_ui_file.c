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
 * cg_ui_file.c - the rule file: compiling, new, open, save, reload, the
 * questions before anything is thrown away, and upload / download / compare.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *leaf_or_new(const App *a)
{
    return a->doc.path[0] ? plat_path_leaf(a->doc.path) : "the new file";
}

static uint32_t crc_of(const char *s)
{
    return ctr_crc32((const uint8_t *)s, (uint32_t)strlen(s), 0);
}

void app_editor_set(App *a)
{
    cg_strip_cr(a->text);
    size_t len = strlen(a->text);
    nk_textedit_init_fixed(&a->edit, a->text, CG_DOC_MAX - 1);
    /* init_fixed leaves a one-line box, and as the editor is focused from the
     * start Nuklear never gets to say otherwise: Enter would do nothing */
    a->edit.single_line = 0;
    a->edit.string.buffer.allocated = len;
    a->edit.string.len = nk_utf_len(a->text, (int)len);
    a->text_crc = crc_of(a->text);
    a->follow_cursor = 2;
}

bool app_editor_insert(CgUi *ui, size_t at, const char *text)
{
    App *a = app_of(ui);
    size_t len = strlen(a->text);
    size_t start = at >= len ? len : cg_line_begin(a->text, at);
    char *copy = malloc(CG_DOC_MAX);
    long end = -1;

    if (copy) {
        memcpy(copy, a->text, len + 1);
        end = cg_doc_insert(copy, CG_DOC_MAX - 1, at, text);
    }
    if (end >= 0) {
        /* into the edit box itself, so that Ctrl+Z takes it out again */
        a->edit.cursor = a->edit.select_start = a->edit.select_end =
            (int)cg_utf_count(a->text, start);
        a->edit.mode = NK_TEXT_EDIT_MODE_INSERT;
        if (nk_textedit_paste(&a->edit, copy + start, (int)((size_t)end - start))) {
            a->text[a->edit.string.buffer.allocated] = '\0';
            a->edit.cursor = (int)cg_utf_count(a->text, (size_t)end);
            a->follow_cursor = 2;
        } else {
            end = -1;
        }
    }
    free(copy);
    if (end < 0)
        return false;
    app_text_changed(ui);
    return true;
}

void app_compile_now(CgUi *ui)
{
    App *a = app_of(ui);
    cg_doc_compile(a->text, a->comp);
    a->compile_pending = false;
    a->compile_gen++;
    cg_request_redraw(ui);
}

/* After anything that may have changed the buffer. */
void app_text_changed(CgUi *ui)
{
    App *a = app_of(ui);
    uint32_t crc = crc_of(a->text);
    if (crc == a->text_crc)
        return;
    a->text_crc = crc;
    cg_doc_edited(&a->doc, a->text);
    a->compile_pending = true;
    a->edited_at = plat_now_ms();
    cg_request_redraw(ui);
}

/* A message about a file, naming it by its last part: the bar cuts long lines,
 * and the reason after a long path would be lost. */
static void file_message(CgUi *ui, bool error, const char *text, const char *path)
{
    char out[CG_ERR_MAX + CG_DOC_PATH_MAX];
    ui_short_port(text, path, out, sizeof out);
    cg_message(ui, error, "%s", out);
}

static void remember_file(CgUi *ui)
{
    App *a = app_of(ui);
    snprintf(ui->settings.last_file, sizeof ui->settings.last_file, "%s", a->doc.path);
}

bool app_load(CgUi *ui, const char *path)
{
    App *a = app_of(ui);
    char err[CG_ERR_MAX + CG_DOC_PATH_MAX];
    if (cg_doc_load(&a->doc, path, a->text, CG_DOC_MAX, err, sizeof err)) {
        char text[sizeof err + 16];
        snprintf(text, sizeof text, "Not opened: %s", err);
        file_message(ui, true, text, path);
        return false;
    }
    a->disk_gone = false;
    app_editor_set(a);
    app_compile_now(ui);
    remember_file(ui);
    cg_message(ui, false, "Opened %s", a->doc.path);
    return true;
}

static bool open_done(CgUi *ui, const char *path, void *user)
{
    App *a = app_of(ui);
    char err[CG_ERR_MAX + CG_DOC_PATH_MAX];
    if (cg_doc_load(&a->doc, path, a->text, CG_DOC_MAX, err, sizeof err)) {
        ui_short_port(err, path, ui->dlg_error, sizeof ui->dlg_error);
        return false;
    }
    a->disk_gone = false;
    app_editor_set(a);
    app_compile_now(ui);
    remember_file(ui);
    cg_message(ui, false, "Opened %s", a->doc.path);
    return true;
}

static void do_download(CgUi *ui)
{
    App *a = app_of(ui);
    const char *why = cg_link_download(a->link);
    if (why)
        cg_message(ui, true, "Not downloaded: %s", why);
    else
        a->download_crc = a->text_crc;
}

static void do_action(CgUi *ui, AppAction act)
{
    App *a = app_of(ui);
    switch (act) {
    case ACT_NEW:
        cg_doc_new(&a->doc, a->text, CG_DOC_MAX);
        app_editor_set(a);
        app_compile_now(ui);
        remember_file(ui);
        cg_message(ui, false, "New file");
        break;
    case ACT_OPEN:
        cg_file_dialog(ui, "Open a rule file", false, ".ctr",
                       a->doc.path[0] ? a->doc.path : NULL, open_done, NULL);
        break;
    case ACT_RELOAD:
        if (a->doc.path[0]) {
            char path[CG_DOC_PATH_MAX];
            snprintf(path, sizeof path, "%s", a->doc.path);
            app_load(ui, path);
        }
        break;
    case ACT_DOWNLOAD:
        do_download(ui);
        break;
    case ACT_QUIT:
        a->quit_confirmed = true;
        cg_quit(ui);
        break;
    default:
        break;
    }
}

static void guard_answer(CgUi *ui, CgAnswer ans, void *user)
{
    AppAction act = (AppAction)(intptr_t)user;
    if (ans == CG_ANSWER_OK)
        app_save(ui, act);
    else if (ans == CG_ANSWER_ALT)
        do_action(ui, act);
}

void app_guard(CgUi *ui, AppAction act)
{
    App *a = app_of(ui);
    if (!a->doc.modified) {
        do_action(ui, act);
        return;
    }
    char text[300];
    snprintf(text, sizeof text, "%.200s has unsaved changes. Save them first?", leaf_or_new(a));
    cg_confirm(ui, "Unsaved changes", text, "Save", "Discard", guard_answer,
               (void *)(intptr_t)act);
}

static void write_file(CgUi *ui, const char *path)
{
    App *a = app_of(ui);
    char err[CG_ERR_MAX + CG_DOC_PATH_MAX];
    if (cg_doc_save(&a->doc, path, a->text, err, sizeof err)) {
        char text[sizeof err + 16];
        snprintf(text, sizeof text, "Not saved: %s", err);
        file_message(ui, true, text, path);
        return;
    }
    a->disk_gone = false;
    remember_file(ui);
    cg_message(ui, false, "Saved %s", a->doc.path);
    AppAction then = a->after_save;
    a->after_save = ACT_NONE;
    do_action(ui, then);
}

static void replace_answer(CgUi *ui, CgAnswer ans, void *user)
{
    App *a = app_of(ui);
    if (ans == CG_ANSWER_OK)
        write_file(ui, a->replace_path);
}

static bool save_done(CgUi *ui, const char *path, void *user)
{
    App *a = app_of(ui);
    if (plat_file_exists(path) && strcmp(path, a->doc.path) != 0) {
        snprintf(a->replace_path, sizeof a->replace_path, "%s", path);
        char text[320];
        snprintf(text, sizeof text, "%.200s already exists. Replace it?", plat_path_leaf(path));
        cg_confirm(ui, "Replace file", text, "Replace", NULL, replace_answer, NULL);
        return true;
    }
    write_file(ui, path);
    return true;
}

void app_save_as(CgUi *ui, AppAction then)
{
    App *a = app_of(ui);
    a->after_save = then;
    cg_file_dialog(ui, "Save the rules as", true, ".ctr",
                   a->doc.path[0] ? a->doc.path : NULL, save_done, NULL);
}

static void conflict_answer(CgUi *ui, CgAnswer ans, void *user)
{
    App *a = app_of(ui);
    if (ans == CG_ANSWER_ALT)
        do_action(ui, ACT_RELOAD);
    else
        cg_doc_disk_ack(&a->doc);     /* keep the editor's text */
}

static void ask_conflict(CgUi *ui)
{
    App *a = app_of(ui);
    char text[320];
    snprintf(text, sizeof text,
             "%.160s was changed on disk, and the editor has changes of its own. "
             "Which do you want to keep?", leaf_or_new(a));
    cg_confirm(ui, "Changed in two places", text, "Keep editor", "Use disk",
               conflict_answer, NULL);
}

void app_save(CgUi *ui, AppAction then)
{
    App *a = app_of(ui);
    if (!a->doc.path[0]) {
        app_save_as(ui, then);
        return;
    }
    if (cg_doc_disk_changed(&a->doc) == 1) {
        ask_conflict(ui);             /* do not overwrite it unasked */
        return;
    }
    a->after_save = then;
    write_file(ui, a->doc.path);
}

void app_check_disk(CgUi *ui)
{
    App *a = app_of(ui);
    int k = cg_doc_disk_changed(&a->doc);
    if (k < 0) {
        if (!a->disk_gone)
            cg_message(ui, true, "%s is no longer on disk; the editor still has the text",
                       plat_path_leaf(a->doc.path));
        a->disk_gone = true;
        return;
    }
    a->disk_gone = false;
    if (k != 1)
        return;
    if (a->doc.modified) {
        ask_conflict(ui);
        return;
    }
    char path[CG_DOC_PATH_MAX], err[CG_ERR_MAX + CG_DOC_PATH_MAX];
    snprintf(path, sizeof path, "%s", a->doc.path);
    size_t cursor = (size_t)a->edit.cursor;
    float scroll = a->edit.scrollbar.y;
    if (cg_doc_load(&a->doc, path, a->text, CG_DOC_MAX, err, sizeof err)) {
        cg_doc_disk_ack(&a->doc);     /* say it once */
        char text[sizeof err + 40];
        snprintf(text, sizeof text, "Changed on disk but not reloaded: %s", err);
        file_message(ui, true, text, path);
        return;
    }
    app_editor_set(a);
    a->edit.cursor = (int)cursor < a->edit.string.len ? (int)cursor : a->edit.string.len;
    a->edit.scrollbar.y = scroll;
    a->follow_cursor = 0;
    app_compile_now(ui);
    cg_message(ui, false, "Reloaded %s: it changed on disk", path);
}

static void replace_with_download(CgUi *ui, const char *data)
{
    App *a = app_of(ui);
    /* a text that belongs to no file: saving must ask where */
    cg_doc_new(&a->doc, a->text, CG_DOC_MAX);
    snprintf(a->text, CG_DOC_MAX, "%s", data);
    app_editor_set(a);
    cg_doc_edited(&a->doc, a->text);
    app_compile_now(ui);
}

void app_download_done(CgUi *ui, const cg_event *ev)
{
    App *a = app_of(ui);
    if (!ev->ok || !ev->data) {
        cg_message(ui, true, "Not downloaded: %s", ev->text);
        return;
    }
    if (ev->data_len >= CG_DOC_MAX) {
        cg_message(ui, true, "Not downloaded: the module's text is too large for the editor");
        return;
    }
    if (a->text_crc != a->download_crc || ui->dialog != DLG_NONE) {
        cg_message(ui, true, "Download dropped: the editor was changed while it ran");
        return;
    }
    replace_with_download(ui, ev->data);
    cg_message(ui, false, "%s; not yet saved to a file", ev->text);
}

bool app_quit_ok(CgUi *ui)
{
    App *a = app_of(ui);
    if (!a || !a->doc.modified || a->quit_confirmed)
        return true;
    app_guard(ui, ACT_QUIT);
    return false;
}

void app_upload(CgUi *ui)
{
    App *a = app_of(ui);
    app_compile_now(ui);
    if (!a->comp->ok) {
        cg_message(ui, true, "Not uploaded, the rules do not compile: %s", a->comp->error);
        return;
    }
    const char *why = cg_link_upload(a->link, a->comp->blob, a->comp->blob_len,
                                     a->text, strlen(a->text));
    if (why)
        cg_message(ui, true, "Not uploaded: %s", why);
    else
        cg_message(ui, false, "Uploading ...");
}

void app_compare(CgUi *ui)
{
    App *a = app_of(ui);
    app_compile_now(ui);
    if (!a->comp->ok) {
        cg_message(ui, true, "Not compared, the rules do not compile: %s", a->comp->error);
        return;
    }
    const char *why = cg_link_compare(a->link, a->comp->blob, a->comp->blob_len,
                                      a->text, strlen(a->text));
    if (why)
        cg_message(ui, true, "Not compared: %s", why);
}
