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
 * cg_ui_app.c - the pages' shared state: created at start, updated once a
 * frame from the link (events, monitor records, status), and a few drawing
 * helpers.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool app_connected(const App *a) { return a->snap.state == CG_CONNECTED; }

bool app_init(CgUi *ui)
{
    App *a = calloc(1, sizeof *a);
    if (!a)
        return false;
    ui->pages = a;
    a->text = calloc(1, CG_DOC_MAX);
    a->comp = calloc(1, sizeof *a->comp);
    a->mon = cg_mon_new();
    a->link = cg_link_create(0);
    if (!a->text || !a->comp || !a->mon || !a->link) {
        app_shutdown(ui);
        return false;
    }
    a->drawn_page = -1;
    snprintf(a->sim_volts[0], sizeof a->sim_volts[0], "0");
    snprintf(a->sim_volts[1], sizeof a->sim_volts[1], "0");
    snprintf(a->sim_volts[2], sizeof a->sim_volts[2], "13.8");
    cg_link_snapshot(a->link, &a->snap);

    /* the rule file: --open, else where the program was left */
    cg_doc_new(&a->doc, a->text, CG_DOC_MAX);
    app_editor_set(a);
    const char *file = ui->opt_open[0] ? ui->opt_open : ui->settings.last_file;
    if (file[0] && (ui->opt_open[0] || plat_file_exists(file)))
        app_load(ui, file);
    app_compile_now(ui);

    a->nports = cg_ports_list(a->ports, APP_PORTS);
    a->ports_at = plat_now_ms();
    if (ui->opt_port[0])
        snprintf(a->port_field, sizeof a->port_field, "%s", ui->opt_port);
    else if (ui->settings.last_port[0])
        snprintf(a->port_field, sizeof a->port_field, "%s", ui->settings.last_port);
    if (ui->opt_port[0])
        app_connect(ui);
    return true;
}

void app_shutdown(CgUi *ui)
{
    App *a = app_of(ui);
    if (!a)
        return;
    app_sim_shutdown(a);
    cg_link_destroy(a->link);
    cg_mon_free(a->mon);
    app_help_free(a);
    free(a->sim_view);
    free(a->comp);
    free(a->text);
    free(a);
    ui->pages = NULL;
}

void app_connect(CgUi *ui)
{
    App *a = app_of(ui);
    const char *why = cg_link_connect(a->link, a->port_field);
    if (why)
        cg_message(ui, true, "Cannot connect: %s", why);
    else
        cg_message(ui, false, "Connecting to %s ...", a->port_field);
    cg_link_snapshot(a->link, &a->snap);
}

void app_monitor_set(CgUi *ui, bool on)
{
    App *a = app_of(ui);
    const char *why = cg_link_monitor(a->link, on, a->mon_sent);
    if (why) {
        cg_message(ui, true, "Cannot %s the monitor: %s", on ? "start" : "stop", why);
        return;
    }
    a->mon_want = on;
}

/* The link's own sentences name the port in full. */
static void link_message(CgUi *ui, bool error, const char *text)
{
    char out[320];
    ui_short_port(text, app_of(ui)->snap.port, out, sizeof out);
    cg_message(ui, error, "%s", out);
}

static void events(CgUi *ui)
{
    App *a = app_of(ui);
    cg_event ev;
    while (cg_link_next_event(a->link, &ev)) {
        switch (ev.type) {
        case CG_EV_CONNECT:
            a->mon_want = false;
            if (ev.ok) {
                cg_link_snapshot(a->link, &a->snap);
                snprintf(ui->settings.last_port, sizeof ui->settings.last_port,
                         "%s", a->snap.port);
            }
            cg_link_snapshot(a->link, &a->snap);
            link_message(ui, !ev.ok, ev.text);
            break;
        case CG_EV_DISCONNECTED:
        case CG_EV_LOST:
        case CG_EV_REBOOT:
            if (ev.type != CG_EV_REBOOT || ev.ok)
                a->mon_want = false;
            cg_link_snapshot(a->link, &a->snap);
            link_message(ui, !ev.ok, ev.text);
            break;
        case CG_EV_DOWNLOAD:
            app_download_done(ui, &ev);
            break;
        case CG_EV_UPLOAD:
            if (!ev.ok && ev.rule >= 0 && a->comp->ok && ev.rule < a->comp->nrules)
                cg_message(ui, true, "%s (the rule at line %d)", ev.text,
                           a->comp->rules[ev.rule].line);
            else
                cg_message(ui, !ev.ok, "%s", ev.text);
            break;
        case CG_EV_MONITOR:
            if (!ev.ok)
                a->mon_want = false;
            cg_message(ui, !ev.ok, "%s", ev.text);
            break;
        default:
            cg_message(ui, !ev.ok, "%s", ev.text);
            break;
        }
        cg_event_free(&ev);
    }
}

void app_tick(CgUi *ui)
{
    App *a = app_of(ui);
    uint64_t now = plat_now_ms();

    events(ui);

    /* bounded, so that a flood cannot hold up the frame for ever */
    static cg_rec recs[1024];
    for (int k = 0; k < 40; k++) {
        int n = cg_link_read_monitor(a->link, recs, 1024);
        for (int i = 0; i < n; i++)
            cg_mon_add(a->mon, &recs[i], now);
        if (n)
            a->mon_last_ms = now;
        if (n < 1024)
            break;
    }
    cg_link_snapshot(a->link, &a->snap);
    cg_link_set_vars_polling(a->link, ui->page == CG_PAGE_DEVICE);

    /* a screenshot of the Monitor page should have something on it */
    if (ui->no_save && ui->page == CG_PAGE_MONITOR && app_connected(a) &&
        a->snap.op == CG_OP_NONE && !a->mon_started_once) {
        a->mon_started_once = true;
        app_monitor_set(ui, true);
    }

    if ((a->snap.state == CG_DISCONNECTED || a->snap.state == CG_LOST) &&
        now - a->ports_at >= 1000) {
        a->ports_at = now;
        a->nports = cg_ports_list(a->ports, APP_PORTS);
    }
    if (!a->port_field[0] && a->nports && a->ports[0].is_module)
        snprintf(a->port_field, sizeof a->port_field, "%s", a->ports[0].path);

    if (a->compile_pending && now - a->edited_at >= COMPILE_MS)
        app_compile_now(ui);
    if (now - a->disk_at >= 1000 && ui->dialog == DLG_NONE) {
        a->disk_at = now;
        app_check_disk(ui);
    }
    app_sim_poll(ui);

    if (a->compile_pending || a->snap.state == CG_CONNECTING ||
        a->snap.op != CG_OP_NONE || a->job ||
        (a->mon_want && ui->page == CG_PAGE_MONITOR))
        cg_animate(ui, 100);
}

void app_page_begin(CgUi *ui)
{
    App *a = app_of(ui);
    if (a->drawn_page != (int)ui->page) {
        /* edit fields are told apart only by their order in the window */
        nk_edit_unfocus(ui->ctx);
        a->drawn_page = (int)ui->page;
        if (ui->page == CG_PAGE_RULES)
            a->follow_cursor = 2;
    }
}

/* ---- drawing helpers ------------------------------------------------ */

float ui_mono_w(const CgUi *ui)
{
    return ui->mono->width(ui->mono->userdata, ui->mono->height, "0", 1);
}

void ui_mono(CgUi *ui, const char *s, struct nk_color col)
{
    nk_style_push_font(ui->ctx, ui->mono);
    nk_label_colored(ui->ctx, s, NK_TEXT_LEFT, col);
    nk_style_pop_font(ui->ctx);
}

void ui_mono_at(CgUi *ui, struct nk_rect r, const char *s, struct nk_color col)
{
    struct nk_command_buffer *cb = nk_window_get_canvas(ui->ctx);
    r.y += (r.h - ui->mono->height) / 2.0f;
    r.h = ui->mono->height;
    nk_draw_text(cb, r, s, (int)strlen(s), ui->mono, nk_rgba(0, 0, 0, 0), col);
}

void ui_label(CgUi *ui, const char *s, struct nk_color col)
{
    nk_label_colored(ui->ctx, s, NK_TEXT_LEFT, col);
}

bool ui_button(CgUi *ui, const char *label, const char *tip, bool enabled)
{
    cg_tip(ui, tip);
    if (!enabled)
        nk_widget_disable_begin(ui->ctx);
    bool hit = nk_button_label(ui->ctx, label) != 0;
    if (!enabled)
        nk_widget_disable_end(ui->ctx);
    return hit && enabled;
}

void ui_short_port(const char *text, const char *port, char *out, size_t cap)
{
    const char *at = port[0] ? strstr(text, port) : NULL;
    if (at)
        snprintf(out, cap, "%.*s%s%s", (int)(at - text), text, plat_path_leaf(port),
                 at + strlen(port));
    else
        snprintf(out, cap, "%s", text);
}

void ui_data_hex(const ctr_frame *f, char *out, size_t cap)
{
    size_t at = 0;
    out[0] = '\0';
    if (f->flags & CTR_FF_RTR) {
        snprintf(out, cap, "remote request");
        return;
    }
    for (int i = 0; i < f->dlc && i < 8 && at + 4 < cap; i++)
        at += (size_t)snprintf(out + at, cap - at, i ? " %02X" : "%02X", f->data[i]);
}

void ui_id_hex(uint32_t id, int ext, char *out, size_t cap)
{
    snprintf(out, cap, ext ? "%08X" : "%03X", id);
}

float ui_room(CgUi *ui, struct nk_rect inner, float keep)
{
    struct nk_rect next = nk_widget_bounds(ui->ctx);
    float h = inner.y + inner.h - next.y - keep - S(ui, 16);
    return h > S(ui, 40) ? h : S(ui, 40);
}
