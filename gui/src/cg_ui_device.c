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
 * cg_ui_device.c - the Device page: counters, inputs, outputs, variables,
 * erase and reboot. Everything shown is from the link's snapshot and is greyed
 * once it is older than 2 s.
 */
#include "cg_ui_app.h"

#include <stdio.h>

#define OLD_MS 2000u
#define VROW   20.0f

static void erase_answer(CgUi *ui, CgAnswer ans, void *user)
{
    if (ans != CG_ANSWER_OK)
        return;
    const char *why = cg_link_erase(app_of(ui)->link);
    if (why)
        cg_message(ui, true, "Not erased: %s", why);
}

static void reboot_answer(CgUi *ui, CgAnswer ans, void *user)
{
    if (ans != CG_ANSWER_OK)
        return;
    const char *why = cg_link_reboot(app_of(ui)->link);
    if (why)
        cg_message(ui, true, "Not rebooted: %s", why);
}

static void head(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const cg_snapshot *s = &a->snap;
    bool can = app_connected(a) && s->op == CG_OP_NONE;
    char line[160];
    struct nk_color col = t->text_dim;

    nk_layout_row_template_begin(c, S(ui, BTN_H));
    nk_layout_row_template_push_dynamic(c);
    nk_layout_row_template_push_static(c, S(ui, 180));
    nk_layout_row_template_push_static(c, S(ui, 100));
    nk_layout_row_template_end(c);

    if (!s->have_status) {
        snprintf(line, sizeof line, "No values: no module has been connected.");
    } else if (app_connected(a) && s->status_age_ms <= OLD_MS) {
        snprintf(line, sizeof line, "Live from the module, %.1f s old; up %u s",
                 s->status_age_ms / 1000.0, s->st.uptime_ms / 1000);
        col = t->ok;
    } else {
        snprintf(line, sizeof line, "%s: these values are %u s old.",
                 app_connected(a) ? "The module is not answering" : "Not connected",
                 s->status_age_ms / 1000);
        col = t->warn;
    }
    ui_label(ui, line, col);
    if (ui_button(ui, "Erase configuration",
                  "Remove the stored rules; the module then forwards nothing", can))
        cg_confirm(ui, "Erase configuration",
                   "Erase the rules stored in the module? It will then be silent on both "
                   "buses until new rules are uploaded.", "Erase", NULL, erase_answer, NULL);
    if (ui_button(ui, "Reboot", "Restart the module", can))
        cg_confirm(ui, "Reboot",
                   "Restart the module? Nothing is forwarded while it restarts, and you "
                   "have to connect again.", "Reboot", NULL, reboot_answer, NULL);
}

static void buses(CgUi *ui, bool live)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const ctr_status *st = &a->snap.st;
    static const char *const name[] = { "Received", "Sent", "Receive lost", "Send lost",
                                        "Bus-off count", "Errors", "Error state",
                                        "Error counters tx/rx" };
    static const char *const state[] = { "active", "warning", "passive", "bus off" };
    struct nk_color col = live ? t->text : t->text_faint;

    cg_section(ui, "Buses");
    nk_layout_row_dynamic(c, S(ui, VROW), 3);
    ui_label(ui, "", col);
    ui_label(ui, "bus a", t->text_dim);
    ui_label(ui, "bus b", t->text_dim);
    for (int r = 0; r < 8; r++) {
        nk_layout_row_dynamic(c, S(ui, VROW), 3);
        ui_label(ui, name[r], t->text_dim);
        for (int b = 0; b < CTR_NBUS; b++) {
            const ctr_bus_status *k = &st->bus[b];
            char buf[32];
            struct nk_color vc = col;
            const uint32_t v[] = { k->rx, k->tx, k->rx_lost, k->tx_lost, k->busoff, k->errors };
            if (!a->snap.have_status) {
                snprintf(buf, sizeof buf, "-");
            } else if (r < 6) {
                snprintf(buf, sizeof buf, "%u", v[r]);
                if (live && r >= 2 && v[r])
                    vc = t->warn;
            } else if (r == 6) {
                snprintf(buf, sizeof buf, "%s",
                         k->mode == CTR_CAN_OFF ? "off" : state[k->state < 4 ? k->state : 3]);
                if (live && k->state)
                    vc = k->state == 3 ? t->alarm : t->warn;
            } else {
                snprintf(buf, sizeof buf, "%u / %u", k->tec, k->rec);
            }
            ui_label(ui, buf, vc);
        }
    }
}

static void row2(CgUi *ui, const char *k, const char *v, struct nk_color col)
{
    nk_layout_row_dynamic(ui->ctx, S(ui, VROW), 2);
    ui_label(ui, k, ui->theme->text_dim);
    ui_label(ui, v, col);
}

static void totals(CgUi *ui, bool live)
{
    App *a = app_of(ui);
    const CgTheme *t = ui->theme;
    const ctr_status *st = &a->snap.st;
    struct nk_color col = live ? t->text : t->text_faint;
    static const char *const name[] = { "Forwarded", "Rewritten", "Dropped", "Generated" };
    const uint32_t v[] = { st->n_fwd, st->n_rewritten, st->n_drop, st->n_generated };
    char buf[32];

    cg_section(ui, "Totals");
    for (int i = 0; i < 4; i++) {
        snprintf(buf, sizeof buf, a->snap.have_status ? "%u" : "-", v[i]);
        row2(ui, name[i], buf, col);
    }
    cg_section(ui, "Inputs and outputs");
    static const char *const in[] = { "IN1", "IN2", "Supply" };
    for (int i = 0; i < CTR_NIN; i++) {
        if (a->snap.have_status)
            snprintf(buf, sizeof buf, "%.2f V", st->in_mv[i] / 1000.0);
        else
            snprintf(buf, sizeof buf, "-");
        row2(ui, in[i], buf, col);
    }
    for (int i = 0; i < 2; i++) {
        bool on = (st->out_state >> i) & 1;
        row2(ui, i ? "OUT2" : "OUT1", !a->snap.have_status ? "-" : on ? "on" : "off",
             live && on ? t->ok : col);
    }
}

static void variables(CgUi *ui)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;
    const cg_snapshot *s = &a->snap;
    bool named = a->comp->ok && s->have_config && a->comp->blob_crc == s->cfg_crc;
    bool live = app_connected(a) && s->have_vars && s->vars_age_ms <= OLD_MS;
    int n = s->have_config ? s->cfg_nvars : 0;
    char head_text[160];

    cg_section(ui, "Variables");
    nk_layout_row_dynamic(c, S(ui, VROW), 1);
    if (!s->have_status)
        snprintf(head_text, sizeof head_text, "-");
    else if (!s->have_config)
        snprintf(head_text, sizeof head_text, "The module holds no configuration.");
    else if (!n)
        snprintf(head_text, sizeof head_text, "The module's rules use no variables.");
    else if (!s->have_vars)
        snprintf(head_text, sizeof head_text, app_connected(a) && s->st.running
                 ? "Reading ..." : "%d variables; no values.", n);
    else
        snprintf(head_text, sizeof head_text, "%s%s",
                 named ? "Names from the rules in the editor." :
                 "The editor's rules are not the module's, so there are no names.",
                 live ? "" : "  Values are old.");
    ui_label(ui, head_text, live || !n ? t->text_dim : t->warn);
    if (!s->have_vars)
        return;
    for (int i = 0; i < n; i++) {
        if (i % 3 == 0)
            nk_layout_row_dynamic(c, S(ui, VROW), 6);
        char name[40], val[24];
        if (named && i < a->comp->nvars)
            snprintf(name, sizeof name, "%s", a->comp->var_name[i]);
        else
            snprintf(name, sizeof name, "var %d", i);
        snprintf(val, sizeof val, "%d", s->vars[i]);
        ui_label(ui, name, t->text_dim);
        ui_label(ui, val, live ? t->text : t->text_faint);
    }
}

void cg_page_device(CgUi *ui, struct nk_rect inner)
{
    App *a = app_of(ui);
    struct nk_context *c = ui->ctx;
    bool live = app_connected(a) && a->snap.have_status && a->snap.status_age_ms <= OLD_MS;

    head(ui, inner);
    nk_layout_row_dynamic(c, ui_room(ui, inner, 0), 1);
    if (!nk_group_begin(c, "device", 0))
        return;

    float h = S(ui, VROW) * 9 + S(ui, 26) * 2 + c->style.window.spacing.y * 13;
    nk_layout_row_dynamic(c, h, 2);
    if (nk_group_begin(c, "buses", NK_WINDOW_NO_SCROLLBAR)) {
        buses(ui, live);
        nk_group_end(c);
    }
    if (nk_group_begin(c, "totals", NK_WINDOW_NO_SCROLLBAR)) {
        totals(ui, live);
        nk_group_end(c);
    }
    variables(ui);
    nk_group_end(c);
}
