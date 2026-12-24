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
 * cg_ui_top.c - the bar across the top: port, connection and module state.
 */
#include "cg_ui_app.h"

#include <stdio.h>
#include <string.h>

#define STALE_MS 1000

static void port_combo(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    char current[80] = "Ports";
    for (int i = 0; i < a->nports; i++)
        if (!strcmp(a->ports[i].path, a->port_field))
            snprintf(current, sizeof current, "%.70s", plat_path_leaf(a->ports[i].path));
    if (!a->nports)
        snprintf(current, sizeof current, "no serial ports");

    cg_tip(ui, "The serial ports found on this computer. The module's own are listed first");
    if (nk_combo_begin_label(c, current, nk_vec2(S(ui, 440), S(ui, 260)))) {
        nk_layout_row_dynamic(c, S(ui, 24), 1);
        for (int i = 0; i < a->nports; i++) {
            char lab[CG_PORT_LABEL + CG_PORT_PATH + 8];
            if (strcmp(a->ports[i].label, plat_path_leaf(a->ports[i].path)) != 0)
                snprintf(lab, sizeof lab, "%s  %s", plat_path_leaf(a->ports[i].path),
                         a->ports[i].label);
            else
                snprintf(lab, sizeof lab, "%s", a->ports[i].path);
            if (nk_combo_item_label(c, lab, NK_TEXT_LEFT))
                snprintf(a->port_field, sizeof a->port_field, "%s", a->ports[i].path);
        }
        if (!a->nports)
            nk_label(c, "None found. Type a path instead.", NK_TEXT_LEFT);
        nk_combo_end(c);
    }
}

static void connect_row(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const cg_snapshot *s = &a->snap;
    bool idle = s->state == CG_DISCONNECTED || s->state == CG_LOST;

    nk_layout_row_template_begin(c, S(ui, 30));
    nk_layout_row_template_push_static(c, S(ui, 190));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 110));
    nk_layout_row_template_push_static(c, S(ui, 250));
    nk_layout_row_template_end(c);

    if (!idle)
        nk_widget_disable_begin(c);
    port_combo(ui);
    cg_tip(ui, "The port to connect to. Pick one from the list or type a path");
    nk_flags f = nk_edit_string_zero_terminated(c,
        (idle ? NK_EDIT_FIELD : NK_EDIT_READ_ONLY) | NK_EDIT_SIG_ENTER,
        a->port_field, sizeof a->port_field, nk_filter_default);
    if (!idle)
        nk_widget_disable_end(c);

    if (idle) {
        cg_tip(ui, "Open the port and ask the module what it is");
        if (cg_primary_button(ui, "Connect") || (f & NK_EDIT_COMMITED))
            app_connect(ui);
    } else {
        const char *lab = s->state == CG_CONNECTING ? "Cancel" : "Disconnect";
        cg_tip(ui, "Close the port");
        if (nk_button_label(c, lab))
            cg_link_disconnect(a->link);
    }

    const char *what = NULL;
    switch (s->op) {
    case CG_OP_UPLOAD:   what = "Uploading"; break;
    case CG_OP_DOWNLOAD: what = "Downloading"; break;
    case CG_OP_COMPARE:  what = "Comparing"; break;
    case CG_OP_ERASE:    what = "Erasing"; break;
    case CG_OP_REBOOT:   what = "Rebooting"; break;
    default: break;
    }
    if (what) {
        struct nk_rect r;
        if (nk_widget(&r, c)) {
            struct nk_command_buffer *cb = nk_window_get_canvas(c);
            const CgTheme *t = ui->theme;
            char lab[48];
            int pc = s->progress;
            if (s->op == CG_OP_ERASE || s->op == CG_OP_REBOOT)
                snprintf(lab, sizeof lab, "%s ...", what);
            else
                snprintf(lab, sizeof lab, "%s %d%%", what, pc);
            nk_fill_rect(cb, r, S(ui, 3), t->panel_alt);
            nk_fill_rect(cb, nk_rect(r.x, r.y, r.w * (float)pc / 100.0f, r.h), S(ui, 3),
                         t->accent_dim);
            nk_stroke_rect(cb, r, S(ui, 3), 1.0f, t->border);
            float tw = cg_text_width(ui, lab, (int)strlen(lab));
            nk_draw_text(cb, nk_rect(r.x + (r.w - tw) / 2,
                                     r.y + (r.h - c->style.font->height) / 2, tw + 2,
                                     c->style.font->height),
                         lab, (int)strlen(lab), c->style.font, nk_rgba(0, 0, 0, 0), t->text);
        }
    } else {
        nk_skip(c);
    }
}

static void bus_text(const ctr_bus_status *b, char name, char *out, size_t cap,
                     int *level)
{
    static const char *const state[] = { "ok", "warning", "passive", "BUS OFF" };
    *level = 0;
    if (b->mode == CTR_CAN_OFF || !b->bitrate) {
        snprintf(out, cap, "%c: off", name);
        return;
    }
    int st = b->state < 4 ? b->state : 3;
    char rate[16];
    if (b->bitrate % 1000 == 0)
        snprintf(rate, sizeof rate, "%uk", (unsigned)(b->bitrate / 1000));
    else
        snprintf(rate, sizeof rate, "%.1fk", b->bitrate / 1000.0);
    snprintf(out, cap, "%c: %s%s %s", name, rate,
             b->mode == CTR_CAN_LISTEN ? " listen" : "", state[st]);
    *level = st == 0 ? 0 : st == 3 ? 2 : 1;
}

typedef struct {
    char text[320];
    struct nk_color col;
    float w;                    /* 0: the rest of the row */
} Item;

static void state_row(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const cg_snapshot *s = &a->snap;
    Item it[7];
    int n = 0;

    memset(it, 0, sizeof it);
#define ADD(colour, ...) do { \
        snprintf(it[n].text, sizeof it[n].text, __VA_ARGS__); \
        it[n].col = (colour); \
        it[n].w = cg_text_width(ui, it[n].text, (int)strlen(it[n].text)) + S(ui, 8); \
        n++; } while (0)

    bool stale = s->state == CG_CONNECTED && (!s->have_status || s->status_age_ms > STALE_MS);
    switch (s->state) {
    case CG_CONNECTED:
        if (stale)
            ADD(t->warn, "\xe2\x97\x8f not answering (%.0f s)", s->status_age_ms / 1000.0);
        else
            ADD(t->ok, "\xe2\x97\x8f connected");
        break;
    case CG_CONNECTING: ADD(t->warn, "\xe2\x97\x8f connecting"); break;
    case CG_LOST:       ADD(t->alarm, "\xe2\x97\x8f connection lost"); break;
    default:
        ADD(s->error[0] ? t->alarm : t->text_dim, "\xe2\x97\x8f not connected");
        break;
    }

    if (s->state == CG_CONNECTED && s->have_status) {
        struct nk_color dim = stale ? t->text_faint : t->text_dim;
        ADD(dim, "firmware %.24s", s->fw_version);
        if (s->st.running) {
            ADD(stale ? dim : t->ok, "running");
        } else if (s->st.cfg_err) {
            char buf[64];
            ADD(t->alarm, "error: %s", ctr_link_status_text(s->st.cfg_err, buf, sizeof buf));
        } else {
            ADD(t->warn, "no configuration");
        }
        for (int b = 0; b < CTR_NBUS; b++) {
            char txt[64];
            int level;
            bus_text(&s->st.bus[b], (char)('a' + b), txt, sizeof txt, &level);
            struct nk_color col = level == 2 ? t->alarm : level == 1 ? t->warn : t->text;
            ADD(stale ? dim : col, "%s", txt);
        }
        ADD(stale ? dim : t->text, "supply %.1f V", s->st.in_mv[2] / 1000.0);
    } else if (s->state == CG_CONNECTING) {
        ADD(t->text_dim, "%.300s", s->port);
    } else if (s->error[0]) {
        char why[sizeof s->error];
        ui_short_port(s->error, s->port, why, sizeof why);
        ADD(t->alarm, "%s", why);
    }
    if (n)
        it[n - 1].w = 0;
#undef ADD

    float gap = S(ui, 14);
    nk_layout_row_template_begin(c, S(ui, 22));
    for (int i = 0; i < n; i++) {
        if (it[i].w > 0)
            nk_layout_row_template_push_static(c, it[i].w + gap);
        else
            nk_layout_row_template_push_dynamic(c);
    }
    nk_layout_row_template_end(c);
    for (int i = 0; i < n; i++) {
        if (it[i].w == 0)
            cg_tip(ui, it[i].text);
        nk_label_colored(c, it[i].text, NK_TEXT_LEFT, it[i].col);
    }
}

void cg_topbar(CgUi *ui, struct nk_rect r)
{
    struct nk_context *c = ui->ctx;

    nk_style_push_style_item(c, &c->style.window.fixed_background,
                             nk_style_item_color(ui->theme->rail));
    nk_style_push_vec2(c, &c->style.window.padding, nk_vec2(S(ui, 14), S(ui, 8)));
    nk_style_push_vec2(c, &c->style.window.spacing, nk_vec2(S(ui, 8), S(ui, 6)));

    if (nk_begin(c, "status", r, NK_WINDOW_NO_SCROLLBAR)) {
        connect_row(ui);
        state_row(ui);
    }
    nk_end(c);
    nk_style_pop_vec2(c);
    nk_style_pop_vec2(c);
    nk_style_pop_style_item(c);
}
