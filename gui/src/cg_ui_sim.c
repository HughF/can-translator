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
 * cg_ui_sim.c - the Simulate page: a log file through the editor's rules.
 *
 * Loading and running happen on a thread of their own: a long log must not
 * stop the window.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SROW 20.0f

static int sim_thread(void *arg)
{
    SimJob *j = arg;
    cg_log log;
    j->rc = cg_log_load(&log, j->path, NULL, NULL, j->err, sizeof j->err);
    if (!j->rc) {
        j->rc = cg_sim_run(&j->result, j->blob, &log, j->in_mv, j->err, sizeof j->err);
        cg_log_free(&log);
    }
    SDL_AtomicSet(&j->done, 1);
    cg_wake();
    return 0;
}

void app_sim_start(CgUi *ui)
{
    App *a = app_of(ui);
    int32_t mv[CTR_NIN];
    static const char *const name[] = { "IN1", "IN2", "the supply" };

    if (a->job) {
        a->sim_again = true;
        return;
    }
    if (!a->sim_path[0]) {
        snprintf(a->sim_error, sizeof a->sim_error, "Choose a log file first.");
        return;
    }
    for (int i = 0; i < CTR_NIN; i++)
        if (cg_parse_volts(a->sim_volts[i], &mv[i])) {
            snprintf(a->sim_error, sizeof a->sim_error,
                     "The voltage for %s is not a number from 0 to 40.", name[i]);
            return;
        }
    if (a->compile_pending)
        app_compile_now(ui);
    if (!a->comp->ok) {
        snprintf(a->sim_error, sizeof a->sim_error, "The rules do not compile: %s",
                 a->comp->error);
        return;
    }
    SimJob *j = calloc(1, sizeof *j);
    if (!j) {
        snprintf(a->sim_error, sizeof a->sim_error, "Out of memory.");
        return;
    }
    snprintf(j->path, sizeof j->path, "%s", a->sim_path);
    memcpy(j->blob, a->comp->blob, a->comp->blob_len);
    memcpy(j->in_mv, mv, sizeof mv);
    j->crc = a->comp->blob_crc;
    j->thread = SDL_CreateThread(sim_thread, "cg_sim", j);
    if (!j->thread) {
        snprintf(a->sim_error, sizeof a->sim_error, "Cannot start: %s", SDL_GetError());
        free(j);
        return;
    }
    a->job = j;
    a->sim_error[0] = '\0';
}

void app_sim_poll(CgUi *ui)
{
    App *a = app_of(ui);
    SimJob *j = a->job;

    if (j && SDL_AtomicGet(&j->done)) {
        SDL_WaitThread(j->thread, NULL);
        a->job = NULL;
        cg_sim_free(&a->sim);
        a->sim_have = false;
        a->sim_view_stale = true;
        a->sim_crc = j->crc;
        if (j->rc) {
            ui_short_port(j->err, j->path, a->sim_error, sizeof a->sim_error);
        } else {
            a->sim = j->result;
            a->sim_have = true;
            a->sim_error[0] = '\0';
        }
        free(j);
        cg_request_redraw(ui);
        if (a->sim_again) {
            a->sim_again = false;
            app_sim_start(ui);
        }
    }
    /* run again when the rules recompile into something else */
    if (a->sim_seen_gen != a->compile_gen && !a->compile_pending) {
        a->sim_seen_gen = a->compile_gen;
        if (a->job) {
            if (a->comp->ok && a->comp->blob_crc != a->job->crc)
                a->sim_again = true;
        } else if (a->sim_have && a->comp->ok && a->comp->blob_crc != a->sim_crc) {
            app_sim_start(ui);
        }
    }
}

void app_sim_shutdown(App *a)
{
    if (a->job) {
        SDL_WaitThread(a->job->thread, NULL);
        cg_sim_free(&a->job->result);
        free(a->job);
        a->job = NULL;
    }
    cg_sim_free(&a->sim);
}

static bool log_done(CgUi *ui, const char *path, void *user)
{
    App *a = app_of(ui);
    snprintf(a->sim_path, sizeof a->sim_path, "%s", path);
    app_sim_start(ui);
    return true;
}

static void build_view(App *a)
{
    free(a->sim_view);
    a->sim_view = NULL;
    a->sim_nview = 0;
    a->sim_view_stale = false;
    if (!a->sim_have || !a->sim.nrows)
        return;
    a->sim_view = malloc((size_t)a->sim.nrows * sizeof *a->sim_view);
    if (!a->sim_view)
        return;
    for (int i = 0; i < a->sim.nrows; i++)
        if (!a->sim_diff_only || a->sim.rows[i].flags != CG_SIM_UNCHANGED)
            a->sim_view[a->sim_nview++] = i;
}

static void frame_text(const ctr_frame *f, char *out, size_t cap)
{
    char id[12], data[40];
    ui_id_hex(f->id, f->flags & CTR_FF_EXT, id, sizeof id);
    ui_data_hex(f, data, sizeof data);
    snprintf(out, cap, "%c %s  %s", f->bus ? 'b' : 'a', id, data);
}

typedef struct { float time, frame, mark; } Cols;

static void row_layout(CgUi *ui, const Cols *k, float h)
{
    struct nk_context *c = ui->ctx;
    nk_layout_row_template_begin(c, h);
    nk_layout_row_template_push_static(c, k->time);
    nk_layout_row_template_push_static(c, k->frame);
    nk_layout_row_template_push_static(c, k->frame);
    nk_layout_row_template_push_static(c, k->mark);
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_end(c);
}

static void results(CgUi *ui, struct nk_rect inner, bool outdated)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    float cw = ui_mono_w(ui);
    Cols k = { cw * 13, cw * 36, S(ui, 90) };

    row_layout(ui, &k, S(ui, SROW));
    static const char *const head[] = { "Time (s)", "Received", "Sent by the rules",
                                        "Result", "Outputs" };
    for (int i = 0; i < 5; i++)
        ui_label(ui, head[i], t->text_dim);

    int n = a->sim_have ? a->sim_nview : 0;
    nk_layout_row_dynamic(c, ui_room(ui, inner, 0), 1);
    struct nk_list_view view;
    if (!nk_list_view_begin(c, &view, "simrows", NK_WINDOW_BORDER, (int)S(ui, SROW), n))
        return;
    if (!n) {
        nk_layout_row_dynamic(c, S(ui, SROW), 1);
        ui_label(ui, a->job ? "Running ..."
                     : a->sim_have ? "No frame was changed or dropped."
                     : "Choose a log, saved by the Monitor page or by cantr monitor.",
                 t->text_faint);
    }
    for (int v = view.begin; v < view.end && v < n; v++) {
        const cg_sim_row *r = &a->sim.rows[a->sim_view[v]];
        char buf[80], pins[96] = "";
        const char *mark = "";
        struct nk_color col = outdated ? t->text_faint : t->text;
        struct nk_color mc = t->text_dim;

        if (r->flags & CG_SIM_BUS_OFF)      mark = "BUS OFF", mc = t->alarm;
        else if (r->flags & CG_SIM_DROPPED) mark = "DROPPED", mc = t->alarm;
        else if (r->flags & CG_SIM_CHANGED) mark = "CHANGED", mc = t->warn;
        else if (r->flags & CG_SIM_GENERATED) mark = "GENERATED", mc = t->trace_b;
        else if (r->flags & CG_SIM_UNCHANGED) mark = "same";
        if (outdated)
            mc = t->text_faint;

        row_layout(ui, &k, S(ui, SROW));
        snprintf(buf, sizeof buf, "%lld.%03lld", r->t_us / 1000000, r->t_us / 1000 % 1000);
        ui_mono(ui, buf, col);
        if (r->has_in) {
            frame_text(&r->in, buf, sizeof buf);
            ui_mono(ui, buf, col);
        } else {
            nk_skip(c);
        }
        if (r->has_out) {
            frame_text(&r->out, buf, sizeof buf);
            ui_mono(ui, buf, col);
        } else {
            nk_skip(c);
        }
        ui_label(ui, mark, mc);
        size_t at = 0;
        for (int p = 0; p < r->npin && at + 10 < sizeof pins; p++) {
            const cg_sim_pin *pin = &a->sim.pins[r->first_pin + p];
            at += (size_t)snprintf(pins + at, sizeof pins - at, "out%d %s ", pin->n + 1,
                                   pin->on ? "on" : "off");
        }
        ui_label(ui, pins, outdated ? t->text_faint : t->ok);
    }
    nk_list_view_end(&view);
}

void cg_page_simulate(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    nk_layout_row_template_begin(c, S(ui, 30));
    nk_layout_row_template_push_static(c, S(ui, 30));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 90));
    nk_layout_row_template_push_static(c, S(ui, 90));
    nk_layout_row_template_end(c);
    ui_label(ui, "Log", t->text_dim);
    cg_tip(ui, "A log in candump -L form");
    nk_flags f = nk_edit_string_zero_terminated(c, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER,
                                                a->sim_path, sizeof a->sim_path,
                                                nk_filter_default);
    if (ui_button(ui, "Choose...", "Pick a log file and run it", true))
        cg_file_dialog(ui, "Open a log", false, ".log", a->sim_path[0] ? a->sim_path : NULL,
                       log_done, NULL);
    cg_tip(ui, "Run the log through the rules in the editor");
    if (cg_primary_button(ui, a->job ? "Running" : "Run") || (f & NK_EDIT_COMMITED))
        app_sim_start(ui);

    static const char *const volt[] = { "IN1 (V)", "IN2 (V)", "Supply (V)" };
    nk_layout_row_template_begin(c, S(ui, 30));
    for (int i = 0; i < CTR_NIN; i++) {
        nk_layout_row_template_push_static(c, S(ui, i == 2 ? 76 : 54));
        nk_layout_row_template_push_static(c, S(ui, 60));
    }
    nk_layout_row_template_push_static(c, S(ui, 260));
    nk_layout_row_template_end(c);
    for (int i = 0; i < CTR_NIN; i++) {
        ui_label(ui, volt[i], t->text_dim);
        cg_tip(ui, "The voltage the rules see during the run");
        nk_edit_string_zero_terminated(c, NK_EDIT_FIELD, a->sim_volts[i],
                                       sizeof a->sim_volts[i], nk_filter_float);
    }
    cg_tip(ui, "Hide the frames that went through unchanged");
    nk_bool was = a->sim_diff_only;
    nk_checkbox_label(c, "only changes and drops", &a->sim_diff_only);
    if (was != a->sim_diff_only)
        a->sim_view_stale = true;

    bool outdated = a->sim_have && (!a->comp->ok || a->comp->blob_crc != a->sim_crc);
    char line[600];
    nk_layout_row_dynamic(c, S(ui, 20), 1);
    if (a->sim_have) {
        const cg_sim *s = &a->sim;
        snprintf(line, sizeof line,
                 "In %u, sent %u: passed %u, rewritten %u, dropped %u, generated %u%s",
                 s->n_in, s->n_out, s->passed, s->ruled, s->dropped, s->generated,
                 a->job ? "   (running again)" : "");
        ui_label(ui, line, outdated ? t->text_faint : t->text);
    } else {
        ui_label(ui, a->job ? "Running ..." : "", t->text_dim);
    }

    /* one line for whatever is wrong */
    struct nk_color col = t->warn;
    line[0] = '\0';
    if (a->sim_error[0])
        snprintf(line, sizeof line, "%s", a->sim_error), col = t->alarm;
    else if (outdated && !a->comp->ok)
        snprintf(line, sizeof line, "These results are from the last rules that compiled. "
                                    "Now: %s", a->comp->error);
    else if (a->sim_have && a->sim.truncated)
        snprintf(line, sizeof line, "Truncated: the log is too long, so the list and the "
                                    "totals cover only its first part.");
    else if (a->sim_have && a->sim.skipped)
        snprintf(line, sizeof line, "%d lines of the log were skipped (unreadable, or not "
                                    "can0 / can1).", a->sim.skipped);
    if (line[0]) {
        nk_layout_row_dynamic(c, S(ui, 20), 1);
        cg_tip(ui, line);
        ui_label(ui, line, col);
    }

    if (a->sim_view_stale)
        build_view(a);
    results(ui, inner, outdated);
}
