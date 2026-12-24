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
 * cg_main.c - the command line, the window and the event loop.
 *
 *   cantr-gui [--page NAME] [--port PATH] [--open FILE.ctr]
 *   cantr-gui --shot FILE.bmp [the options above]
 *   cantr-gui --version | --help
 *
 * Exit status: 0, 1 if the window or the picture failed, 2 bad arguments.
 */
#include <SDL2/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "cg_ui.h"
#include "cg_version.h"

#define SHOT_MS 1000          /* --shot-delay changes it */

/* A -mwindows program has no console; reattach to the one it was started
 * from, so the command-line options can print. */
static void console(void)
{
#ifdef _WIN32
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
#endif
}

static void usage(FILE *f)
{
    fprintf(f,
        "%s %s - %s configuration\n\n"
        "  cantr-gui [options]\n"
        "  --page NAME     start on this page:",
        CANTR_GUI_NAME, CANTR_GUI_VERSION, CANTR_GUI_TITLE);
    for (int i = 0; i < CG_PAGE_COUNT; i++)
        fprintf(f, " %s", cg_pages[i].name);
    fprintf(f,
        "\n"
        "  --port PATH     the module's serial port\n"
        "  --open FILE     a .ctr rule file\n"
        "  --shot FILE     draw for a second, save the window as a BMP and exit\n"
        "  --shot-delay MS how long to draw before the picture (default 1000)\n"
        "  --version\n"
        "  --help\n");
}

static int page_by_name(const char *name)
{
    for (int i = 0; i < CG_PAGE_COUNT; i++) {
        const char *a = cg_pages[i].name, *b = name;
        while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
            a++, b++;
        if (!*a && !*b)
            return i;
    }
    return -1;
}

/* What has been drawn and not yet presented. */
static bool save_shot(SDL_Renderer *ren, const char *path)
{
    int w = 0, h = 0;
    if (SDL_GetRendererOutputSize(ren, &w, &h) != 0 || w <= 0 || h <= 0)
        return false;
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 24, SDL_PIXELFORMAT_BGR24);
    if (!s)
        return false;
    bool ok = SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_BGR24, s->pixels, s->pitch) == 0 &&
              SDL_SaveBMP(s, path) == 0;
    SDL_FreeSurface(s);
    return ok;
}

static int run(const char *port, const char *open, int page, const char *shot,
               uint64_t shot_ms)
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        console();
        fprintf(stderr, "cantr-gui: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "best");

    SDL_Window *win = SDL_CreateWindow(CANTR_GUI_TITLE,
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       1280, 860,
                                       SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE |
                                       SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED |
                                                 SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (win && !ren)
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!win || !ren) {
        console();
        fprintf(stderr, "cantr-gui: cannot open a window: %s\n", SDL_GetError());
        if (win)
            SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    CgUi *ui = cg_ui_create(win, ren, port, open, page, shot != NULL);
    if (!ui) {
        console();
        fprintf(stderr, "cantr-gui: cannot start\n");
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    cg_ui_fit_window(ui);
    SDL_ShowWindow(win);

    int status = 0;
    uint64_t start = plat_now_ms();
    while (!ui->quit) {
        SDL_Event e;
        cg_ui_input_begin(ui);
        /* Sleep until something happens, unless a frame has been asked for
         * or something on screen is moving. A picture is taken on a timer. */
        bool got;
        if (ui->redraw)
            got = SDL_PollEvent(&e) != 0;
        else
            got = SDL_WaitEventTimeout(&e, shot || plat_now_ms() < ui->animate_until
                                           ? 16 : 200) != 0;
        ui->redraw = false;
        if (got) {
            /* A screenshot is of the program alone: the stray pointer and
             * key events a desktop sends a new window are not wanted. */
            do {
                if (!shot || e.type == SDL_USEREVENT)
                    cg_ui_handle_event(ui, &e);
                if (!shot && e.type != SDL_USEREVENT)
                    ui->redraw = true;    /* immediate mode settles a frame late */
            } while (SDL_PollEvent(&e));
        }
        cg_ui_input_end(ui);

        int w = 0, h = 0;
        cg_ui_output_size(ui, &w, &h);
        cg_ui_frame(ui, w, h);
        cg_ui_render(ui);
        if (shot && plat_now_ms() - start >= shot_ms) {
            if (!save_shot(ren, shot)) {
                console();
                fprintf(stderr, "cantr-gui: cannot write %s: %s\n", shot, SDL_GetError());
                status = 1;
            }
            cg_quit(ui);
        }
        SDL_RenderPresent(ren);
    }

    cg_ui_destroy(ui);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return status;
}

int main(int argc, char **argv)
{
    const char *port = NULL, *open = NULL, *shot = NULL;
    int page = -1;
    long shot_ms = SHOT_MS;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(a, "--version") == 0) {
            console();
            printf("%s %s\n", CANTR_GUI_NAME, CANTR_GUI_VERSION);
            return 0;
        }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            console();
            usage(stdout);
            return 0;
        }
        if (strcmp(a, "--shot") == 0 && v)
            shot = v, i++;
        else if (strcmp(a, "--shot-delay") == 0 && v && atol(v) > 0)
            shot_ms = atol(v), i++;
        else if (strcmp(a, "--port") == 0 && v)
            port = v, i++;
        else if (strcmp(a, "--open") == 0 && v)
            open = v, i++;
        else if (strcmp(a, "--page") == 0 && v && (page = page_by_name(v)) >= 0)
            i++;
        else if (strncmp(a, "-psn_", 5) == 0)
            continue;                    /* old macOS Finder launch argument */
        else {
            console();
            fprintf(stderr, "cantr-gui: bad argument %s\n", a);
            usage(stderr);
            return 2;
        }
    }
    return run(port, open, page, shot, (uint64_t)shot_ms);
}
