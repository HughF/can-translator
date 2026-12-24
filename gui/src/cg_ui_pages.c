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
 * cg_ui_pages.c - the page table and the pages' lifetime hooks.
 */
#include "cg_ui_app.h"

#define PAGE(fn) static void draw_##fn(CgUi *ui, struct nk_rect r) \
    { app_page_begin(ui); cg_page_##fn(ui, r); }
PAGE(rules)
PAGE(monitor)
PAGE(simulate)
PAGE(device)
PAGE(help)

const CgPage cg_pages[CG_PAGE_COUNT] = {
    [CG_PAGE_RULES]    = { "Rules", "Write the rules and send them to the module",
                           draw_rules, cg_key_rules, app_tick },
    [CG_PAGE_MONITOR]  = { "Monitor", "Watch the two buses", draw_monitor, NULL, NULL },
    [CG_PAGE_SIMULATE] = { "Simulate", "Run a log through the rules on this computer",
                           draw_simulate, NULL, NULL },
    [CG_PAGE_DEVICE]   = { "Device", "Counters, variables, inputs and outputs",
                           draw_device, NULL, NULL },
    [CG_PAGE_HELP]     = { "Help", "The rule language", draw_help, NULL, NULL },
};

bool cg_pages_init(CgUi *ui)     { return app_init(ui); }
void cg_pages_shutdown(CgUi *ui) { app_shutdown(ui); }
bool cg_pages_quit_ok(CgUi *ui)  { return app_quit_ok(ui); }
