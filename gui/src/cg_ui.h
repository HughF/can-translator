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
 * cg_ui.h - the window: the app struct, the page table and the shared helpers
 *
 * cg_main.c     command line, window, event loop (pages should not need it)
 * cg_ui.c       frame, tabs, message bar, tooltips, font, events
 * cg_ui_top.c   the top bar (cg_topbar)
 * cg_ui_pages.c the page table and the pages' lifetime hooks
 * cg_ui_dialogs.c  the file browser and the yes/no question
 *
 * Layout rule, as in the other programs: the shell computes an exact pixel
 * rect for every region and each region is its own Nuklear window at it. A
 * page is drawn inside the content window; `inner` is its content region.
 * Sizes are unscaled numbers passed through S().
 *
 * To add a page file: write src/cg_ui_xxx.c, add cg_ui_xxx to UI_SRCS in the
 * Makefile, declare its functions and put them in cg_pages[].
 */
#ifndef CG_UI_H
#define CG_UI_H

#include <SDL2/SDL.h>
#include <stdbool.h>

#include "nk.h"
#include "plat.h"
#include "cg_config.h"
#include "cg_theme.h"

/* Unscaled metrics, multiplied by the HiDPI scale at use. */
#define TOP_H        76.0f
#define TABS_H       40.0f
#define MSG_H        32.0f
#define ROW_H        26.0f
#define LABEL_W     150.0f
#define BTN_W        96.0f
#define BTN_H        32.0f
#define DLG_BOTTOM_MARGIN 12.0f

#define FILE_ENTRIES 512

typedef struct CgUi CgUi;

/* ---- pages ---------------------------------------------------------- */

typedef enum {
    CG_PAGE_RULES = 0, CG_PAGE_MONITOR, CG_PAGE_SIMULATE, CG_PAGE_DEVICE,
    CG_PAGE_HELP, CG_PAGE_COUNT
} CgPageId;

typedef struct {
    const char *name;           /* tab label, and what --page takes        */
    const char *hint;           /* tooltip on the tab                      */
    void (*draw)(CgUi *ui, struct nk_rect inner);
    /* Optional. A key press while this page shows and no dialog is open;
     * true if it was used (Nuklear then does not see it). */
    bool (*key)(CgUi *ui, SDL_Keycode key, Uint16 mod);
    /* Optional. Called for EVERY page before each frame, shown or not. */
    void (*tick)(CgUi *ui);
} CgPage;

extern const CgPage cg_pages[CG_PAGE_COUNT];

/* Lifetime hooks, in cg_ui_pages.c. init runs once the window, font and
 * settings exist and opt_port / opt_open are set. quit_ok returns false to
 * keep the program open (ask with cg_confirm, then call cg_quit). */
bool cg_pages_init(CgUi *ui);
void cg_pages_shutdown(CgUi *ui);
bool cg_pages_quit_ok(CgUi *ui);

/* ---- dialogs -------------------------------------------------------- */

typedef enum { DLG_NONE = 0, DLG_FILE, DLG_CONFIRM } CgDialog;

/* The chosen path. Return false to keep the browser open, after putting the
 * reason in ui->dlg_error. */
typedef bool (*CgFileDone)(CgUi *ui, const char *path, void *user);

typedef enum { CG_ANSWER_CANCEL, CG_ANSWER_OK, CG_ANSWER_ALT } CgAnswer;
typedef void (*CgConfirmDone)(CgUi *ui, CgAnswer answer, void *user);

/* Open the file browser. `ext` filters the list (".ctr", ".log"), and is added
 * to a saved name that lacks it; NULL lists everything. `initial` is a path to
 * start at (its folder, and for a save its name), or NULL for the last folder
 * used. */
void cg_file_dialog(CgUi *ui, const char *title, bool save, const char *ext,
                    const char *initial, CgFileDone done, void *user);

/* Ask a question. Buttons: Cancel, `alt` (may be NULL), `ok`. Escape and the
 * close box answer CG_ANSWER_CANCEL. */
void cg_confirm(CgUi *ui, const char *title, const char *text, const char *ok,
                const char *alt, CgConfirmDone done, void *user);

void cg_draw_dialog(CgUi *ui, int w, int h);      /* shell */
void cg_dialog_cancel(CgUi *ui);                  /* shell */

/* ---- the app -------------------------------------------------------- */

struct CgUi {
    struct nk_context *ctx;
    const struct nk_user_font *mono;   /* for the editor and data bytes */
    SDL_Window        *win;
    SDL_Renderer      *ren;

    CgSettings     settings;     /* saved at exit unless no_save           */
    const CgTheme *theme;
    bool           theme_toggle;
    float          scale;
    CgPageId       page, last_page;
    bool           quit;
    bool           no_save;      /* --shot: never write the settings       */
    void          *pages;        /* for the pages' own state               */

    /* from the command line; "" if not given */
    char     opt_port[PLAT_PATH_MAX];
    char     opt_open[PLAT_PATH_MAX];

    /* redraw control: see cg_request_redraw and cg_animate */
    bool     redraw;
    uint64_t animate_until;

    char     msg[320];           /* message bar, see cg_message            */
    bool     msg_error;

    /* dialogs */
    CgDialog dialog;
    char     dlg_title[80];
    char     dlg_error[400];
    CgDialog dlg_measured;
    float    dlg_natural_h;

    bool          file_save;
    char          file_ext[16];          /* "" for any file */
    CgFileDone    file_done;
    void         *file_user;
    char          file_dir[PLAT_PATH_MAX];
    char          file_name[256];
    PlatDirEntry *entries;
    int           n_entries;

    char          confirm_text[320], confirm_ok[24], confirm_alt[24];
    CgConfirmDone confirm_done;
    void         *confirm_user;

    /* tooltips: this frame's candidate, and the one the dwell counts on */
    char     tip_text[320];
    struct nk_rect tip_over;
    char     tip_shown[320];
    uint64_t tip_since_ms;
};

static inline float S(const CgUi *ui, float v) { return v * ui->scale; }

/* Leave one cell of the current row empty. Not nk_spacing(ctx, 1): that
 * wraps onto a new row when it fills the last column, and the next layout
 * call then advances by the row's height a second time. */
static inline void nk_skip(struct nk_context *c)
{
    struct nk_rect unused;
    nk_widget(&unused, c);
}

/* ---- shell, used by cg_main.c --------------------------------------- */

/* NULL on failure. `page` < 0 for the first page. */
CgUi *cg_ui_create(SDL_Window *win, SDL_Renderer *ren, const char *port,
                   const char *open, int page, bool shot);
void  cg_ui_destroy(CgUi *ui);
void  cg_ui_fit_window(CgUi *ui);
void  cg_ui_input_begin(CgUi *ui);
void  cg_ui_input_end(CgUi *ui);
void  cg_ui_handle_event(CgUi *ui, SDL_Event *e);
void  cg_ui_output_size(const CgUi *ui, int *w, int *h);
void  cg_ui_frame(CgUi *ui, int w, int h);
void  cg_ui_render(CgUi *ui);          /* draws; the caller presents */

/* ---- redraw --------------------------------------------------------- */

/* The loop sleeps up to 200 ms when nothing happens, and draws a frame each
 * time it wakes. For more than that: */
void cg_request_redraw(CgUi *ui);      /* one more frame, at once           */
void cg_animate(CgUi *ui, int ms);     /* about 60 frames/s for this long   */
void cg_wake(void);                    /* any thread: end the sleep now     */

/* ---- top bar, cg_ui_top.c ------------------------------------------- */

void cg_topbar(CgUi *ui, struct nk_rect r);

/* ---- helpers, cg_ui.c ----------------------------------------------- */

float cg_text_width(const CgUi *ui, const char *s, int len);
float cg_wrap_height(CgUi *ui, const char *text, float w);
void  cg_label_wrap(CgUi *ui, const char *text, struct nk_color col);
void  cg_tip(CgUi *ui, const char *text);       /* before the widget */
void  cg_tip_rect(CgUi *ui, struct nk_rect over, const char *text);
void  cg_section(CgUi *ui, const char *title);
void  cg_gap(CgUi *ui, float h);
bool  cg_primary_button(CgUi *ui, const char *label);
void  cg_info_row(CgUi *ui, const char *k, const char *v);
void  cg_message(CgUi *ui, bool error, const char *fmt, ...);
bool  cg_typing(const struct nk_context *ctx);
void  cg_quit(CgUi *ui);

#endif /* CG_UI_H */
