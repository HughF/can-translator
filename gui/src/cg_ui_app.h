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
 * cg_ui_app.h - the state the pages share. Private to the cg_ui_*.c pages.
 *
 * cg_ui_app.c      lifetime, the per-frame tick, link events
 * cg_ui_file.c     the rule file: new, open, save, the questions, quitting
 * cg_ui_top.c      the top bar
 * cg_ui_rules.c    cg_ui_monitor.c  cg_ui_sim.c  cg_ui_device.c  cg_ui_help.c
 * cg_ui_pages.c    the page table
 */
#ifndef CG_UI_APP_H
#define CG_UI_APP_H

#include "cg_ui.h"
#include "cg_doc.h"
#include "cg_link.h"
#include "cg_mon.h"
#include "cg_ports.h"
#include "cg_sim.h"
#include "cg_text.h"

#define APP_PORTS     32
#define COMPILE_MS   300

typedef enum { ACT_NONE, ACT_NEW, ACT_OPEN, ACT_RELOAD, ACT_DOWNLOAD, ACT_QUIT } AppAction;

/* A simulation run on its own thread. */
typedef struct {
    SDL_Thread  *thread;
    SDL_atomic_t done;
    char     path[PLAT_PATH_MAX];
    uint8_t  blob[CTR_MAX_BLOB];
    uint32_t crc;
    int32_t  in_mv[CTR_NIN];
    cg_sim   result;
    int      rc;
    char     err[512];
} SimJob;

typedef struct {
    cg_link    *link;
    cg_snapshot snap;
    int         drawn_page;      /* to drop the keyboard focus on a change */

    cg_port  ports[APP_PORTS];
    int      nports;
    uint64_t ports_at;
    char     port_field[PLAT_PATH_MAX];

    /* the rule text */
    cg_doc   doc;
    char    *text;               /* CG_DOC_MAX bytes */
    struct nk_text_edit edit;
    uint32_t text_crc;
    cg_compiled *comp;           /* of the text as last compiled */
    uint32_t compile_gen;
    bool     compile_pending;
    uint64_t edited_at;
    int      goto_line;          /* 0 none */
    int      follow_cursor;      /* frames left to bring the cursor into view */
    float    edit_view_h;
    uint64_t disk_at;
    bool     disk_gone;
    AppAction after_save;
    char     replace_path[PLAT_PATH_MAX];
    uint32_t download_crc;
    bool     quit_confirmed;

    /* monitor */
    cg_mon  *mon;
    bool     mon_want;
    nk_bool  mon_sent;
    bool     mon_started_once;
    uint64_t mon_last_ms;        /* host time of the last record */
    int      filter_bus;         /* 0 both, 1 a, 2 b */
    char     filter_text[32];
    int      send_bus;
    nk_bool  send_ext;
    char     send_id[16], send_data[40];
    char     send_error[120];

    /* simulate */
    char     sim_path[PLAT_PATH_MAX];
    char     sim_volts[CTR_NIN][12];
    SimJob  *job;                /* running, or NULL */
    bool     sim_again;
    bool     sim_have;           /* sim holds a result */
    cg_sim   sim;
    uint32_t sim_crc;            /* rules it was run with */
    uint32_t sim_seen_gen;
    char     sim_error[512];
    nk_bool  sim_diff_only;
    int     *sim_view;           /* row numbers listed */
    int      sim_nview;
    bool     sim_view_stale;

    /* help */
    cg_md_block *help;
    int          nhelp;
} App;

static inline App *app_of(CgUi *ui) { return ui->pages; }

/* cg_ui_app.c */
bool app_init(CgUi *ui);
void app_shutdown(CgUi *ui);
void app_tick(CgUi *ui);
void app_page_begin(CgUi *ui);
void app_connect(CgUi *ui);
void app_monitor_set(CgUi *ui, bool on);
bool app_connected(const App *a);

/* cg_ui_file.c */
void app_editor_set(App *a);             /* after the buffer was replaced */
/* Inserts whole lines before the line holding byte offset `at` (cg_doc_insert)
 * as an edit that can be undone. false when the text is full. */
bool app_editor_insert(CgUi *ui, size_t at, const char *text);
void app_text_changed(CgUi *ui);
void app_compile_now(CgUi *ui);
bool app_load(CgUi *ui, const char *path);
void app_guard(CgUi *ui, AppAction act); /* asks first if there are changes */
void app_save(CgUi *ui, AppAction then);
void app_save_as(CgUi *ui, AppAction then);
void app_check_disk(CgUi *ui);
void app_download_done(CgUi *ui, const cg_event *ev);
bool app_quit_ok(CgUi *ui);
void app_upload(CgUi *ui);
void app_compare(CgUi *ui);

/* pages */
void cg_page_rules(CgUi *ui, struct nk_rect r);
bool cg_key_rules(CgUi *ui, SDL_Keycode key, Uint16 mod);
void cg_page_monitor(CgUi *ui, struct nk_rect r);
void cg_page_simulate(CgUi *ui, struct nk_rect r);
void cg_page_device(CgUi *ui, struct nk_rect r);
void cg_page_help(CgUi *ui, struct nk_rect r);
void app_help_free(App *a);

/* simulate, cg_ui_sim.c */
void app_sim_start(CgUi *ui);
void app_sim_poll(CgUi *ui);
void app_sim_shutdown(App *a);

/* small drawing helpers, cg_ui_app.c */
float ui_mono_w(const CgUi *ui);         /* width of one monospace character */
void  ui_mono(CgUi *ui, const char *s, struct nk_color col);
void  ui_mono_at(CgUi *ui, struct nk_rect r, const char *s, struct nk_color col);
void  ui_label(CgUi *ui, const char *s, struct nk_color col);
bool  ui_button(CgUi *ui, const char *label, const char *tip, bool enabled);
/* `text` with the full path of a port or file replaced by its last part, so that the
 * reason after it is not pushed off the screen. */
void  ui_short_port(const char *text, const char *port, char *out, size_t cap);
void  ui_data_hex(const ctr_frame *f, char *out, size_t cap);
void  ui_id_hex(uint32_t id, int ext, char *out, size_t cap);
/* Room left below the current position of the window, less `keep` pixels. */
float ui_room(CgUi *ui, struct nk_rect inner, float keep);

#endif
