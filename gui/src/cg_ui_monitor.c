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
 * cg_ui_monitor.c - the Monitor page: table of IDs, trace, send one frame.
 *
 * Both lists are nk_list_view's, so only the rows in sight are drawn however
 * many are held.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <string.h>

#define MROW        22.0f
#define CHANGED_MS  1000u

typedef struct {
    float bus, dir, id, count, period, len, data, btn;
} Cols;

static Cols cols(const CgUi *ui)
{
    float cw = ui_mono_w(ui);
    Cols k = { S(ui, 28), S(ui, 26), cw * 9 + S(ui, 4), S(ui, 68), S(ui, 72), S(ui, 28),
               cw * 24 + S(ui, 6), S(ui, 78) };
    return k;
}

static void table_row_layout(CgUi *ui, const Cols *k)
{
    struct nk_context *c = ui->ctx;
    nk_layout_row_template_begin(c, S(ui, MROW));
    nk_layout_row_template_push_static(c, k->bus);
    nk_layout_row_template_push_static(c, k->dir);
    nk_layout_row_template_push_static(c, k->id);
    nk_layout_row_template_push_static(c, k->count);
    nk_layout_row_template_push_static(c, k->period);
    nk_layout_row_template_push_static(c, k->len);
    nk_layout_row_template_push_static(c, k->data);
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, k->btn);
    nk_layout_row_template_end(c);
}

static void add_rule(CgUi *ui, const cg_row *row)
{
    App *a = app_of(ui);
    char skel[96], ins[100];

    app_compile_now(ui);
    int earlier = cg_doc_match_rule(a->comp, row->bus, row->id, row->ext);
    int earlier_line = earlier >= 0 ? a->comp->rules[earlier].line : 0;

    cg_doc_rule_skeleton(row->bus, row->id, row->ext, skel, sizeof skel);
    size_t len = strlen(a->text);
    snprintf(ins, sizeof ins, "%s%s", len && !(len > 1 && !strcmp(a->text + len - 2, "\n\n"))
             ? "\n" : "", skel);
    if (!app_editor_insert(ui, len, ins)) {
        cg_message(ui, true, "Not added: the text is full");
        return;
    }
    /* the cursor at the end of the comment line, ready to be replaced */
    if (a->edit.cursor > 0)
        a->edit.cursor--;
    a->edit.select_start = a->edit.select_end = a->edit.cursor;
    app_compile_now(ui);
    ui->page = CG_PAGE_RULES;
    if (earlier_line)
        cg_message(ui, true, "Rule added, but the rule at line %d matches this ID first, "
                             "so the new one will not run", earlier_line);
    else
        cg_message(ui, false, "Rule added for bus %c ID %X", 'a' + row->bus, row->id);
    cg_request_redraw(ui);
}

static void data_cell(CgUi *ui, const cg_row *row, uint64_t now, bool live,
                      struct nk_color col)
{
    struct nk_context *c = ui->ctx;
    struct nk_rect r;
    if (!nk_widget(&r, c))
        return;
    if (row->rtr) {
        ui_mono_at(ui, r, "remote request", col);
        return;
    }
    float cw = ui_mono_w(ui);
    for (int i = 0; i < row->dlc; i++) {
        struct nk_rect b = nk_rect(r.x + (float)i * cw * 3, r.y, cw * 2 + 2, r.h);
        bool hot = live && row->changed_ms[i] && now - row->changed_ms[i] < CHANGED_MS;
        if (hot)
            nk_fill_rect(nk_window_get_canvas(c),
                         nk_rect(b.x - 1, b.y + 2, b.w, b.h - 4), S(ui, 2),
                         ui->theme->accent);
        char hex[3];
        snprintf(hex, sizeof hex, "%02X", row->data[i]);
        ui_mono_at(ui, b, hex, hot ? ui->theme->text_on_accent : col);
    }
}

static void table(CgUi *ui, const cg_filter *f, float h, bool live)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    Cols k = cols(ui);
    static int idx[CG_MON_MAX_ROWS];
    int n = 0, total = cg_mon_rows(a->mon);
    uint64_t now = plat_now_ms();

    for (int i = 0; i < total; i++) {
        const cg_row *q = cg_mon_row(a->mon, i);
        if (cg_filter_match(f, q->bus, q->id))
            idx[n++] = i;
    }

    table_row_layout(ui, &k);
    static const char *const head[] = { "Bus", "Dir", "ID", "Count", "Period", "Len",
                                        "Data", "Rule in the editor", "" };
    for (int i = 0; i < 9; i++)
        ui_label(ui, head[i], t->text_dim);

    nk_layout_row_dynamic(c, h, 1);
    struct nk_list_view view;
    if (!nk_list_view_begin(c, &view, "ids", NK_WINDOW_BORDER, (int)S(ui, MROW), n))
        return;
    if (!n) {
        nk_layout_row_dynamic(c, S(ui, MROW), 1);
        ui_label(ui, total ? "Nothing matches the filter."
                           : a->mon_want && app_connected(a)
                               ? "Running, no frames seen. A module with no configuration has both buses off."
                           : app_connected(a) ? "No frames yet. Press Start."
                                              : "No frames. Connect to the module first.",
                 t->text_faint);
    }
    for (int v = view.begin; v < view.end && v < n; v++) {
        const cg_row *q = cg_mon_row(a->mon, idx[v]);
        char buf[64];
        uint64_t quiet = (uint64_t)(q->period_ms * 5);
        bool current = live && now - q->last_host_ms < (quiet > 2000 ? quiet : 2000);
        struct nk_color col = current ? t->text : t->text_faint;

        table_row_layout(ui, &k);
        ui_label(ui, q->bus ? "b" : "a", col);
        ui_label(ui, q->tx ? "tx" : "rx", q->tx ? t->text_dim : col);
        ui_id_hex(q->id, q->ext, buf, sizeof buf);
        ui_mono(ui, buf, col);
        snprintf(buf, sizeof buf, "%u", q->count);
        ui_label(ui, buf, col);
        if (q->period_ms > 0)
            snprintf(buf, sizeof buf, q->period_ms < 10 ? "%.1f ms" : "%.0f ms", q->period_ms);
        else
            snprintf(buf, sizeof buf, "-");
        ui_label(ui, buf, col);
        snprintf(buf, sizeof buf, "%d", q->dlc);
        ui_label(ui, buf, col);
        data_cell(ui, q, now, live, col);

        int rule = q->tx ? -1 : cg_doc_match_rule(a->comp, q->bus, q->id, q->ext);
        if (rule >= 0) {
            const cg_rule *r = &a->comp->rules[rule];
            if (r->name[0])
                snprintf(buf, sizeof buf, "%s (line %d)", r->name, r->line);
            else
                snprintf(buf, sizeof buf, "line %d", r->line);
            ui_label(ui, buf, current ? t->ok : col);
        } else {
            nk_skip(c);
        }
        if (q->tx)
            nk_skip(c);
        else if (ui_button(ui, "Add rule",
                           "Append a rule for this bus and ID to the editor", true))
            add_rule(ui, q);
    }
    nk_list_view_end(&view);
}

static void trace(CgUi *ui, const cg_filter *f, struct nk_rect inner, float keep, bool live)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    int total = 0;
    const cg_rec *win[128];

    cg_mon_trace_window(a->mon, f, 0, win, 0, &total);
    char head[160];
    snprintf(head, sizeof head, "Trace, newest first: %d frames%s%s", total,
             total != cg_mon_trace_len(a->mon) ? " match the filter" : "",
             cg_mon_paused(a->mon) ? "  (paused)" : "");
    nk_layout_row_dynamic(c, S(ui, 20), 1);
    ui_label(ui, head, cg_mon_paused(a->mon) ? t->warn : t->text_dim);

    nk_layout_row_dynamic(c, ui_room(ui, inner, keep), 1);
    struct nk_list_view view;
    if (!nk_list_view_begin(c, &view, "trace", NK_WINDOW_BORDER, (int)S(ui, MROW - 4), total))
        return;
    int want = view.end - view.begin;
    if (want > 128)
        want = 128;
    int got = want > 0 ? cg_mon_trace_window(a->mon, f, view.begin, win, want, &total) : 0;
    float cw = ui_mono_w(ui);
    for (int i = got - 1; i >= 0; i--) {
        const cg_rec *r = win[i];
        char line[128], data[40], id[12];
        struct nk_rect b;
        nk_layout_row_dynamic(c, S(ui, MROW - 4), 1);
        if (!nk_widget(&b, c))
            continue;
        ui_data_hex(&r->f, data, sizeof data);
        ui_id_hex(r->f.id, r->f.flags & CTR_FF_EXT, id, sizeof id);
        snprintf(line, sizeof line, "%7u.%03u  %c  %s  %-8s  [%d]  %s", r->ts_ms / 1000,
                 r->ts_ms % 1000, r->f.bus ? 'b' : 'a', r->tx ? "tx" : "rx", id, r->f.dlc, data);
        if (b.w > cw * 10)
            ui_mono_at(ui, b, line, !live ? t->text_faint : r->tx ? t->text_dim : t->text);
    }
    nk_list_view_end(&view);
}

static bool save_trace_to(CgUi *ui, const char *path)
{
    App *a = app_of(ui);
    char err[512];
    if (cg_mon_save(a->mon, path, NULL, err, sizeof err)) {
        char why[sizeof err];
        ui_short_port(err, path, why, sizeof why);
        cg_message(ui, true, "Not saved: %s", why);
        return false;
    }
    cg_message(ui, false, "Saved %d frames to %s", cg_mon_trace_len(a->mon), path);
    return true;
}

static void replace_trace(CgUi *ui, CgAnswer ans, void *user)
{
    if (ans == CG_ANSWER_OK)
        save_trace_to(ui, app_of(ui)->replace_path);
}

static bool trace_done(CgUi *ui, const char *path, void *user)
{
    App *a = app_of(ui);
    if (plat_file_exists(path)) {
        char text[320];
        snprintf(a->replace_path, sizeof a->replace_path, "%s", path);
        snprintf(text, sizeof text, "%.200s already exists. Replace it?", plat_path_leaf(path));
        cg_confirm(ui, "Replace file", text, "Replace", NULL, replace_trace, NULL);
        return true;
    }
    save_trace_to(ui, path);
    return true;
}

static void controls(CgUi *ui, const cg_filter *f, bool filter_bad)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    static const float w[] = { 70, 118, 74, 20, 110, 76, 64, 108 };

    nk_layout_row_template_begin(c, S(ui, 30));
    for (int i = 0; i < 8; i++)
        nk_layout_row_template_push_static(c, S(ui, w[i]));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_end(c);

    if (a->mon_want) {
        if (ui_button(ui, "Stop", "Stop the module sending what it sees", true))
            app_monitor_set(ui, false);
    } else {
        cg_tip(ui, "Ask the module to send every frame it sees");
        if (cg_primary_button(ui, "Start"))
            app_monitor_set(ui, true);
    }
    cg_tip(ui, "Also show the frames the module sends");
    nk_bool sent = a->mon_sent;
    nk_checkbox_label(c, "sent frames", &a->mon_sent);
    if (sent != a->mon_sent && a->mon_want)
        app_monitor_set(ui, true);

    static const char *const buses[] = { "both", "bus a", "bus b" };
    cg_tip(ui, "Which bus to list");
    a->filter_bus = nk_combo(c, buses, 3, a->filter_bus, (int)S(ui, 24),
                             nk_vec2(S(ui, 90), S(ui, 120)));
    ui_label(ui, "ID", t->text_dim);
    cg_tip(ui, filter_bad ? "Not understood: give a hex ID or a range such as 200-2FF"
                          : "Hex ID or range such as 200-2FF; empty for all");
    if (filter_bad)
        nk_style_push_color(c, &c->style.edit.border_color, t->alarm);
    nk_edit_string_zero_terminated(c, NK_EDIT_FIELD, a->filter_text, sizeof a->filter_text,
                                   nk_filter_default);
    if (filter_bad)
        nk_style_pop_color(c);
    int paused = cg_mon_paused(a->mon);
    if (ui_button(ui, paused ? "Resume" : "Pause",
                  "Hold the trace still; the table keeps updating", true))
        cg_mon_set_paused(a->mon, !paused);
    if (ui_button(ui, "Clear", "Forget the table and the trace", true))
        cg_mon_clear(a->mon);
    if (ui_button(ui, "Save trace", "Save the trace as a candump log", true)) {
        if (!cg_mon_trace_len(a->mon))
            cg_message(ui, true, "Nothing to save: the trace is empty");
        else
            cg_file_dialog(ui, "Save the trace", true, ".log", NULL, trace_done, NULL);
    }

    char buf[160];
    struct nk_color col = t->text_dim;
    uint32_t lost = (a->snap.have_status ? a->snap.st.mon_lost : 0) + a->snap.mon_dropped +
                    cg_mon_rows_dropped(a->mon);
    if (filter_bad) {
        snprintf(buf, sizeof buf, "bad ID filter");
        col = t->alarm;
    } else if (a->mon_want && app_connected(a)) {
        if (lost)
            snprintf(buf, sizeof buf, "running, %u not shown", lost), col = t->warn;
        else
            snprintf(buf, sizeof buf, "running"), col = t->ok;
    } else if (a->mon_last_ms) {
        snprintf(buf, sizeof buf, "stopped, %llu s old",
                 (unsigned long long)((plat_now_ms() - a->mon_last_ms) / 1000));
        col = t->warn;
    } else {
        snprintf(buf, sizeof buf, "stopped");
    }
    cg_tip(ui, lost ? "Frames lost on the way: the module or this program could not keep up. "
                      "Forwarding is not affected" : buf);
    ui_label(ui, buf, col);
}

static void send_row(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    static const float w[] = { 38, 82, 20, 96, 52, 34, 210, 70 };

    nk_layout_row_template_begin(c, S(ui, 30));
    for (int i = 0; i < 8; i++)
        nk_layout_row_template_push_static(c, S(ui, w[i]));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_end(c);

    static const char *const buses[] = { "bus a", "bus b" };
    ui_label(ui, "Send", t->text_dim);
    cg_tip(ui, "The bus to send on");
    a->send_bus = nk_combo(c, buses, 2, a->send_bus, (int)S(ui, 24),
                           nk_vec2(S(ui, 90), S(ui, 90)));
    ui_label(ui, "ID", t->text_dim);
    nk_style_push_font(c, ui->mono);
    cg_tip(ui, "The ID, in hex");
    nk_flags f1 = nk_edit_string_zero_terminated(c, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER,
                                                 a->send_id, sizeof a->send_id,
                                                 nk_filter_default);
    nk_style_pop_font(c);
    cg_tip(ui, "A 29-bit ID");
    nk_checkbox_label(c, "ext", &a->send_ext);
    ui_label(ui, "data", t->text_dim);
    nk_style_push_font(c, ui->mono);
    cg_tip(ui, "Up to 8 bytes in hex, such as 11 22 AA");
    nk_flags f2 = nk_edit_string_zero_terminated(c, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER,
                                                 a->send_data, sizeof a->send_data,
                                                 nk_filter_default);
    nk_style_pop_font(c);
    if (ui_button(ui, "Send", "Send this one frame", true) ||
        ((f1 | f2) & NK_EDIT_COMMITED)) {
        ctr_frame fr;
        const char *why = cg_parse_frame(a->send_bus, a->send_id, a->send_ext,
                                         a->send_data, &fr);
        if (!why)
            why = cg_link_send(a->link, &fr);
        snprintf(a->send_error, sizeof a->send_error, "%s", why ? why : "");
        if (why)
            cg_message(ui, true, "Not sent: %s", why);
    }
    if (a->send_error[0])
        cg_tip(ui, a->send_error);
    ui_label(ui, a->send_error, t->alarm);
}

void cg_page_monitor(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    cg_filter f;
    bool bad = cg_filter_parse(a->filter_text, &f) != 0;
    f.bus = a->filter_bus - 1;
    bool live = a->mon_want && app_connected(a) && a->snap.status_age_ms < 1000;

    controls(ui, &f, bad);

    /* what is left, less the send row, two headings and the gaps */
    float room = ui_room(ui, inner, S(ui, 30 + MROW + 20 + 30));
    table(ui, &f, room * 0.55f, live);
    trace(ui, &f, inner, S(ui, 30 + 7), live);
    send_row(ui);
}
