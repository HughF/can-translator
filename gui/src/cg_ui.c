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
 * cg_ui.c - window shell: frame, tabs, message bar, tooltips, font, events
 */
#define NK_IMPLEMENTATION
#define NK_SDL_RENDERER_IMPLEMENTATION
#include "nk.h"
#include "nuklear_sdl_renderer.h"

#include "cg_ui.h"
#include "cg_version.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BASE_W 1280
#define BASE_H 860
#define WIN_MIN_W 1000
#define WIN_MIN_H 640
#define WIN_MAX_FRAC 0.88f

/* ------------------------------------------------------------------ */
/* Tooltips                                                            */
/*                                                                     */
/* Every control that does something says what it does when the pointer */
/* rests on it. cg_tip() is called immediately before the widget,       */
/* because the bounds tested are the ones the next widget occupies.     */
/* Nuklear's own nk_tooltip() clips at the window edge and only answers */
/* for the focused window; this draws into the overlay buffer instead.  */
/* ------------------------------------------------------------------ */

#define TIP_DELAY_MS  700
#define TIP_MAX_W     360.0f
#define TIP_MAX_LINES 6

typedef struct { int off, len; } TipLine;

float cg_text_width(const CgUi *ui, const char *s, int len)
{
    const struct nk_user_font *f = ui->ctx->style.font;
    if (!f || len <= 0)
        return 0.0f;
    return f->width(f->userdata, f->height, s, len);
}

static int wrap_text(const CgUi *ui, const char *s, float w, TipLine *out, int max_out)
{
    float space = cg_text_width(ui, " ", 1);
    int lines = 0, start = 0, i = 0;
    float cur = 0.0f;

    while (s[i]) {
        int ws = i;
        while (s[i] && s[i] != ' ')
            i++;
        float word = cg_text_width(ui, s + ws, i - ws);

        if (cur > 0.0f && cur + space + word > w) {
            if (out && lines < max_out) {
                out[lines].off = start;
                out[lines].len = ws - 1 - start;
            }
            lines++;
            start = ws;
            cur = word;
        } else {
            cur += (cur > 0.0f ? space : 0.0f) + word;
        }
        while (s[i] == ' ')
            i++;
    }
    if (out && lines < max_out) {
        out[lines].off = start;
        out[lines].len = i - start;
    }
    return lines + 1;
}

float cg_wrap_height(CgUi *ui, const char *text, float w)
{
    int n = wrap_text(ui, text, w, NULL, 0);
    return (float)n * (ui->ctx->style.font->height + S(ui, 4));
}

void cg_label_wrap(CgUi *ui, const char *text, struct nk_color col)
{
    struct nk_context *c = ui->ctx;
    struct nk_rect region = nk_window_get_content_region(c);
    float w = region.w - c->style.window.padding.x * 2.0f - S(ui, 8);
    if (w < S(ui, 60))
        w = S(ui, 60);
    nk_layout_row_dynamic(c, cg_wrap_height(ui, text, w) + S(ui, 2), 1);
    nk_label_colored_wrap(c, text, col);
}

void cg_tip(CgUi *ui, const char *text)
{
    struct nk_context *c = ui->ctx;
    if (!text || !text[0] || !c->current || !c->current->layout)
        return;
    if (c->current->popup.active)
        return;
    if (c->input.mouse.buttons[NK_BUTTON_LEFT].down)
        return;

    struct nk_rect b = nk_widget_bounds(c);
    struct nk_rect clip = c->current->layout->clip;
    if (!nk_input_is_mouse_hovering_rect(&c->input, b) ||
        !nk_input_is_mouse_hovering_rect(&c->input, clip))
        return;

    snprintf(ui->tip_text, sizeof ui->tip_text, "%s", text);
    ui->tip_over = b;
}

void cg_tip_rect(CgUi *ui, struct nk_rect over, const char *text)
{
    if (!text || !text[0])
        return;
    snprintf(ui->tip_text, sizeof ui->tip_text, "%s", text);
    ui->tip_over = over;
}

static void tip_draw(CgUi *ui, int w, int h)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    if (!ui->tip_text[0]) {
        ui->tip_shown[0] = '\0';
        return;
    }
    if (strcmp(ui->tip_text, ui->tip_shown) != 0) {
        snprintf(ui->tip_shown, sizeof ui->tip_shown, "%s", ui->tip_text);
        ui->tip_since_ms = plat_now_ms();
        return;
    }
    if (plat_now_ms() - ui->tip_since_ms < TIP_DELAY_MS)
        return;

    TipLine ln[TIP_MAX_LINES];
    int n = wrap_text(ui, ui->tip_shown, S(ui, TIP_MAX_W), ln, TIP_MAX_LINES);
    if (n > TIP_MAX_LINES)
        n = TIP_MAX_LINES;

    float lh = c->style.font->height + S(ui, 3);
    float pad_x = S(ui, 9), pad_y = S(ui, 6);
    float tw = 0.0f;
    for (int i = 0; i < n; i++) {
        float lw = cg_text_width(ui, ui->tip_shown + ln[i].off, ln[i].len);
        if (lw > tw)
            tw = lw;
    }

    struct nk_rect r;
    r.w = tw + pad_x * 2.0f;
    r.h = (float)n * lh + pad_y * 2.0f;
    r.x = ui->tip_over.x;
    r.y = ui->tip_over.y + ui->tip_over.h + S(ui, 6);
    if (r.y + r.h > (float)h - S(ui, 4))
        r.y = ui->tip_over.y - r.h - S(ui, 6);
    if (r.y < S(ui, 4)) r.y = S(ui, 4);
    if (r.x + r.w > (float)w - S(ui, 4)) r.x = (float)w - r.w - S(ui, 4);
    if (r.x < S(ui, 4)) r.x = S(ui, 4);

    struct nk_command_buffer *cb = &c->overlay;
    nk_command_buffer_init(cb, &c->memory, NK_CLIPPING_ON);
    nk_start_buffer(c, cb);
    nk_push_scissor(cb, nk_rect(0, 0, (float)w, (float)h));

    float rad = S(ui, 3);
    nk_fill_rect(cb, nk_rect(r.x + S(ui, 2), r.y + S(ui, 2), r.w, r.h), rad,
                 nk_rgba(0, 0, 0, t->is_light ? 36 : 90));
    nk_fill_rect(cb, r, rad, t->panel_alt);
    nk_stroke_rect(cb, r, rad, 1.0f, t->border);
    for (int i = 0; i < n; i++) {
        struct nk_rect lr = nk_rect(r.x + pad_x, r.y + pad_y + (float)i * lh, tw, lh);
        nk_draw_text(cb, lr, ui->tip_shown + ln[i].off, ln[i].len, c->style.font,
                     t->panel_alt, t->text);
    }
    nk_finish_buffer(c, cb);
}

/* ------------------------------------------------------------------ */
/* Form helpers                                                        */
/* ------------------------------------------------------------------ */

void cg_section(CgUi *ui, const char *title)
{
    nk_layout_row_dynamic(ui->ctx, S(ui, 26.0f), 1);
    nk_label_colored(ui->ctx, title, NK_TEXT_LEFT, ui->theme->accent);
}

void cg_gap(CgUi *ui, float h)
{
    nk_layout_row_dynamic(ui->ctx, S(ui, h), 1);
    nk_skip(ui->ctx);
}

bool cg_primary_button(CgUi *ui, const char *label)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    nk_style_push_style_item(c, &c->style.button.normal, nk_style_item_color(t->accent));
    nk_style_push_style_item(c, &c->style.button.hover, nk_style_item_color(t->accent_hover));
    nk_style_push_style_item(c, &c->style.button.active, nk_style_item_color(t->accent_dim));
    nk_style_push_color(c, &c->style.button.text_normal, t->text_on_accent);
    nk_style_push_color(c, &c->style.button.text_hover, t->text_on_accent);
    nk_style_push_color(c, &c->style.button.border_color, t->accent);

    bool hit = nk_button_label(c, label) != 0;

    nk_style_pop_color(c);
    nk_style_pop_color(c);
    nk_style_pop_color(c);
    nk_style_pop_style_item(c);
    nk_style_pop_style_item(c);
    nk_style_pop_style_item(c);
    return hit;
}

void cg_info_row(CgUi *ui, const char *k, const char *v)
{
    nk_layout_row_template_begin(ui->ctx, S(ui, 22.0f));
    nk_layout_row_template_push_static(ui->ctx, S(ui, LABEL_W));
    nk_layout_row_template_push_dynamic(ui->ctx);
    nk_layout_row_template_end(ui->ctx);
    nk_label_colored(ui->ctx, k, NK_TEXT_LEFT, ui->theme->text_dim);
    nk_label(ui->ctx, v, NK_TEXT_LEFT);
}

void cg_message(CgUi *ui, bool error, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ui->msg, sizeof ui->msg, fmt, ap);
    va_end(ap);
    ui->msg_error = error;
    ui->redraw = true;
}

/* True while a text or number field has the keyboard. Not
 * nk_item_is_any_active(): that is also true whenever the pointer is over
 * any window, which here is always, and it silently eats every shortcut. */
bool cg_typing(const struct nk_context *ctx)
{
    for (const struct nk_window *w = ctx->begin; w; w = w->next)
        if (!(w->flags & NK_WINDOW_HIDDEN) && (w->edit.active || w->property.active))
            return true;
    return false;
}

/* ------------------------------------------------------------------ */
/* Redraw                                                              */
/* ------------------------------------------------------------------ */

void cg_request_redraw(CgUi *ui) { ui->redraw = true; }

void cg_animate(CgUi *ui, int ms)
{
    uint64_t until = plat_now_ms() + (uint64_t)(ms > 0 ? ms : 0);
    if (until > ui->animate_until)
        ui->animate_until = until;
}

void cg_wake(void)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_USEREVENT;
    SDL_PushEvent(&e);
}

void cg_quit(CgUi *ui) { ui->quit = true; }

/* ------------------------------------------------------------------ */
/* Tabs and message bar                                                */
/* ------------------------------------------------------------------ */

static void draw_tabs(CgUi *ui, struct nk_rect r)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    nk_style_push_style_item(c, &c->style.window.fixed_background, nk_style_item_color(t->rail));
    nk_style_push_vec2(c, &c->style.window.padding, nk_vec2(S(ui, 10), S(ui, 4)));

    if (nk_begin(c, "tabs", r, NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_template_begin(c, S(ui, 30));
        /* Each tab is as wide as its name needs, with the label inset the
         * same on both sides. */
        float pad = S(ui, 16);
        for (int i = 0; i < CG_PAGE_COUNT; i++)
            nk_layout_row_template_push_static(c,
                cg_text_width(ui, cg_pages[i].name, (int)strlen(cg_pages[i].name)) +
                pad * 2.0f + S(ui, 2));
        nk_layout_row_template_push_dynamic(c);
        nk_layout_row_template_push_static(c, S(ui, 120));
        nk_layout_row_template_end(c);

        nk_style_push_vec2(c, &c->style.selectable.padding, nk_vec2(pad, S(ui, 5)));
        for (int i = 0; i < CG_PAGE_COUNT; i++) {
            cg_tip(ui, cg_pages[i].hint);
            nk_bool on = ui->page == (CgPageId)i;
            if (nk_selectable_label(c, cg_pages[i].name, NK_TEXT_LEFT, &on) && on) {
                ui->page = (CgPageId)i;
                ui->redraw = true;
            }
        }
        nk_style_pop_vec2(c);
        nk_skip(c);
        cg_tip(ui, ui->settings.dark ? "Switch to the light theme" : "Switch to the dark theme");
        if (nk_button_label(c, ui->settings.dark ? "Light theme" : "Dark theme")) {
            ui->theme_toggle = true;
            ui->redraw = true;
        }
    }
    nk_end(c);
    nk_style_pop_vec2(c);
    nk_style_pop_style_item(c);
}

static void draw_message(CgUi *ui, struct nk_rect r)
{
    struct nk_context *c = ui->ctx;
    const CgTheme *t = ui->theme;

    nk_style_push_style_item(c, &c->style.window.fixed_background, nk_style_item_color(t->rail));
    nk_style_push_vec2(c, &c->style.window.padding, nk_vec2(S(ui, 14), S(ui, 6)));

    if (nk_begin(c, "action", r, NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_template_begin(c, S(ui, 20));
        nk_layout_row_template_push_dynamic(c);
        nk_layout_row_template_push_static(c, S(ui, 200));
        nk_layout_row_template_end(c);

        if (ui->msg[0]) {
            cg_tip(ui, ui->msg);
            nk_label_colored(c, ui->msg, NK_TEXT_LEFT, ui->msg_error ? t->alarm : t->text_dim);
        } else {
            nk_skip(c);
        }
        nk_label_colored(c, CANTR_GUI_NAME " " CANTR_GUI_VERSION, NK_TEXT_RIGHT, t->text_faint);
    }
    nk_end(c);
    nk_style_pop_vec2(c);
    nk_style_pop_style_item(c);
}

/* ------------------------------------------------------------------ */
/* Frame                                                               */
/* ------------------------------------------------------------------ */

void cg_ui_frame(CgUi *ui, int w, int h)
{
    struct nk_context *c = ui->ctx;

    if (ui->theme_toggle) {
        ui->theme_toggle = false;
        ui->settings.dark = !ui->settings.dark;
        ui->theme = ui->settings.dark ? &CG_THEME_DARK : &CG_THEME_LIGHT;
        cg_theme_apply(c, ui->theme, ui->scale);
        if (!ui->no_save)
            cg_settings_save(&ui->settings);
    }

    for (int i = 0; i < CG_PAGE_COUNT; i++)
        if (cg_pages[i].tick)
            cg_pages[i].tick(ui);
    ui->tip_text[0] = '\0';

    float th = S(ui, TOP_H), tabs = S(ui, TABS_H), mh = S(ui, MSG_H);
    float body_h = (float)h - th - tabs - mh;
    if (body_h < 100.0f)
        body_h = 100.0f;

    cg_topbar(ui, nk_rect(0, 0, (float)w, th));
    draw_tabs(ui, nk_rect(0, th, (float)w, tabs));
    draw_message(ui, nk_rect(0, (float)h - mh, (float)w, mh));

    struct nk_rect content = nk_rect(0, th + tabs, (float)w, body_h);
    nk_style_push_style_item(c, &c->style.window.fixed_background,
                             nk_style_item_color(ui->theme->bg));
    if (nk_begin(c, "content", content, NK_WINDOW_NO_SCROLLBAR)) {
        if (ui->page != ui->last_page) {
            nk_window_set_scroll(c, 0, 0);
            ui->last_page = ui->page;
        }
        cg_pages[ui->page].draw(ui, nk_window_get_content_region(c));
    }
    nk_end(c);
    nk_style_pop_style_item(c);

    if (ui->dialog != DLG_NONE)
        cg_draw_dialog(ui, w, h);

    tip_draw(ui, w, h);
}

/* ------------------------------------------------------------------ */
/* Lifetime and events                                                 */
/* ------------------------------------------------------------------ */

void cg_ui_output_size(const CgUi *ui, int *w, int *h)
{
    *w = *h = 0;
    SDL_GetRendererOutputSize(ui->ren, w, h);
}

/* Drawable pixels per window unit. */
static float pixel_ratio(const CgUi *ui)
{
    int ww = 0, wh = 0, dw = 0, dh = 0;
    SDL_GetWindowSize(ui->win, &ww, &wh);
    cg_ui_output_size(ui, &dw, &dh);
    return (ww > 0 && dw > 0) ? (float)dw / (float)ww : 1.0f;
}

static float detect_scale(const CgUi *ui)
{
    const char *env = getenv("CANTR_GUI_SCALE");
    if (env && atof(env) > 0.1)
        return (float)atof(env);

    int ww = 0, wh = 0, dw = 0, dh = 0;
    SDL_GetWindowSize(ui->win, &ww, &wh);
    cg_ui_output_size(ui, &dw, &dh);
    float scale = ww > 0 ? (float)dw / (float)ww : 1.0f;

    float ddpi = 0;
    if (SDL_GetDisplayDPI(SDL_GetWindowDisplayIndex(ui->win), &ddpi, NULL, NULL) == 0) {
        float dpi_scale = ddpi / 96.0f;
        if (dpi_scale > scale)
            scale = dpi_scale;
    }
    if (scale < 1.0f) scale = 1.0f;
    if (scale > 4.0f) scale = 4.0f;
    return scale;
}

/* The first of the candidates that can be read, or NULL. */
static struct nk_font *add_first(CgUi *ui, struct nk_font_atlas *atlas,
                                 const char *const *candidates,
                                 struct nk_font_config *cfg)
{
    struct nk_font *font = NULL;
    for (int i = 0; candidates[i] && !font; i++) {
        if (!candidates[i][0] || !plat_file_exists(candidates[i]))
            continue;
        font = nk_font_atlas_add_from_file(atlas, candidates[i], 14.0f * ui->scale, cfg);
    }
    return font;
}

static void load_font(CgUi *ui)
{
    struct nk_font_atlas *atlas = NULL;
    nk_sdl_font_stash_begin(&atlas);

    static const nk_rune ranges[] = {
        0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0x2212, 0x2212,
        0x25A0, 0x25FF, 0x2713, 0x2713, 0
    };
    struct nk_font_config cfg = nk_font_config(14.0f * ui->scale);
    cfg.range = ranges;
    cfg.oversample_h = 2;
    cfg.oversample_v = 1;
    cfg.pixel_snap = 0;
    struct nk_font_config mono_cfg = cfg;

    /* A bundled face first, relative to the executable, so the interface
     * reads the same on a machine with no fonts. SDL_GetBasePath because an
     * AppImage mounts somewhere new every run. */
    char bundled[4][512];
    for (int i = 0; i < 4; i++)
        bundled[i][0] = '\0';
    char *base = SDL_GetBasePath();
    if (base) {
        snprintf(bundled[0], sizeof bundled[0], "%sDejaVuSans.ttf", base);
        snprintf(bundled[1], sizeof bundled[1], "%s../share/cantr-gui/DejaVuSans.ttf", base);
        snprintf(bundled[2], sizeof bundled[2], "%sDejaVuSansMono.ttf", base);
        snprintf(bundled[3], sizeof bundled[3], "%s../share/cantr-gui/DejaVuSansMono.ttf", base);
        SDL_free(base);
    }
    const char *sans[] = {
        bundled[0], bundled[1],
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        NULL
    };
    const char *mono[] = {
        bundled[2], bundled[3],
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/dejavu/DejaVuSansMono.ttf",
        "/System/Library/Fonts/Menlo.ttc",
        "/System/Library/Fonts/Monaco.ttf",
        "C:\\Windows\\Fonts\\consola.ttf",
        NULL
    };
    struct nk_font *font = add_first(ui, atlas, sans, &cfg);
    struct nk_font *fixed = add_first(ui, atlas, mono, &mono_cfg);
    nk_sdl_font_stash_end();
    if (font)
        nk_style_set_font(ui->ctx, &font->handle);
    ui->mono = fixed ? &fixed->handle : ui->ctx->style.font;
}

CgUi *cg_ui_create(SDL_Window *win, SDL_Renderer *ren, const char *port,
                   const char *open, int page, bool shot)
{
    CgUi *ui = calloc(1, sizeof *ui);
    if (!ui)
        return NULL;
    ui->win = win;
    ui->ren = ren;
    ui->no_save = shot;
    ui->entries = calloc(FILE_ENTRIES, sizeof *ui->entries);
    if (!ui->entries) {
        free(ui);
        return NULL;
    }
    if (port)
        snprintf(ui->opt_port, sizeof ui->opt_port, "%s", port);
    if (open)
        snprintf(ui->opt_open, sizeof ui->opt_open, "%s", open);

    /* A screenshot looks the same on every machine: defaults only. */
    if (shot)
        cg_settings_default(&ui->settings);
    else
        cg_settings_load(&ui->settings);
    ui->theme = ui->settings.dark ? &CG_THEME_DARK : &CG_THEME_LIGHT;
    ui->scale = detect_scale(ui);
    ui->page = (page >= 0 && page < CG_PAGE_COUNT) ? (CgPageId)page : CG_PAGE_RULES;
    ui->last_page = CG_PAGE_COUNT;

    ui->ctx = nk_sdl_init(ui->win, ui->ren);
    if (!ui->ctx) {
        free(ui->entries);
        free(ui);
        return NULL;
    }
    load_font(ui);
    cg_theme_apply(ui->ctx, ui->theme, ui->scale);

    if (!cg_pages_init(ui)) {
        nk_sdl_shutdown();
        free(ui->entries);
        free(ui);
        return NULL;
    }
    return ui;
}

void cg_ui_fit_window(CgUi *ui)
{
    int base_w = BASE_W, base_h = BASE_H;
    if (!ui->no_save && ui->settings.win_w > 0 && ui->settings.win_h > 0) {
        base_w = ui->settings.win_w;
        base_h = ui->settings.win_h;
    }
    float unit_scale = ui->scale / pixel_ratio(ui);
    float w = (float)base_w * unit_scale, h = (float)base_h * unit_scale;

    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(ui->win), &usable) == 0 &&
        usable.w > 0 && usable.h > 0) {
        float max_w = (float)usable.w * WIN_MAX_FRAC, max_h = (float)usable.h * WIN_MAX_FRAC;
        float shrink = 1.0f;
        if (w > max_w) shrink = max_w / w;
        if (h > max_h && max_h / h < shrink) shrink = max_h / h;
        w *= shrink;
        h *= shrink;
    }
    int min_w = (int)((float)WIN_MIN_W * unit_scale);
    int min_h = (int)((float)WIN_MIN_H * unit_scale);
    SDL_SetWindowMinimumSize(ui->win, min_w, min_h);
    if (w < (float)min_w) w = (float)min_w;
    if (h < (float)min_h) h = (float)min_h;
    SDL_SetWindowSize(ui->win, (int)w, (int)h);
    SDL_SetWindowPosition(ui->win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void cg_ui_destroy(CgUi *ui)
{
    if (!ui)
        return;
    cg_pages_shutdown(ui);
    if (!ui->no_save) {
        /* Remember the size in the same unscaled units fit_window takes. A
         * maximised window's size is not one to come back to. */
        if (!(SDL_GetWindowFlags(ui->win) &
              (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED))) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(ui->win, &ww, &wh);
            float unit_scale = ui->scale / pixel_ratio(ui);
            ui->settings.win_w = (int)((float)ww / unit_scale + 0.5f);
            ui->settings.win_h = (int)((float)wh / unit_scale + 0.5f);
        }
        cg_settings_save(&ui->settings);
    }
    nk_sdl_shutdown();
    free(ui->entries);
    free(ui);
}

void cg_ui_input_begin(CgUi *ui) { nk_input_begin(ui->ctx); }
void cg_ui_input_end(CgUi *ui)   { nk_input_end(ui->ctx); }

void cg_ui_handle_event(CgUi *ui, SDL_Event *e)
{
    if (e->type == SDL_QUIT) {
        if (ui->dialog == DLG_NONE && cg_pages_quit_ok(ui))
            ui->quit = true;
        ui->redraw = true;
        return;
    }
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_ESCAPE && ui->dialog != DLG_NONE) {
            cg_dialog_cancel(ui);
            ui->redraw = true;
            return;
        }
        if (ui->dialog == DLG_NONE && cg_pages[ui->page].key &&
            cg_pages[ui->page].key(ui, k, e->key.keysym.mod)) {
            ui->redraw = true;
            return;
        }
    }
    /* The frame is laid out in drawable pixels; the pointer is reported in
     * window units. They differ on a Retina display. */
    float r = pixel_ratio(ui);
    if (r != 1.0f) {
        if (e->type == SDL_MOUSEMOTION) {
            e->motion.x = (Sint32)((float)e->motion.x * r);
            e->motion.y = (Sint32)((float)e->motion.y * r);
            e->motion.xrel = (Sint32)((float)e->motion.xrel * r);
            e->motion.yrel = (Sint32)((float)e->motion.yrel * r);
        } else if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
            e->button.x = (Sint32)((float)e->button.x * r);
            e->button.y = (Sint32)((float)e->button.y * r);
        }
    }
    nk_sdl_handle_event(e);
}

void cg_ui_render(CgUi *ui)
{
    const struct nk_color bg = ui->theme->bg;
    SDL_SetRenderDrawColor(ui->ren, bg.r, bg.g, bg.b, 255);
    SDL_RenderClear(ui->ren);
    nk_sdl_render(NK_ANTI_ALIASING_ON);
}
