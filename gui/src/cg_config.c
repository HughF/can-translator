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
#include "cg_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONFIG_LEAF "settings.conf"

void cg_settings_default(CgSettings *s)
{
    memset(s, 0, sizeof *s);
    s->dark = true;
    if (!plat_documents_dir(s->file_dir, sizeof s->file_dir))
        snprintf(s->file_dir, sizeof s->file_dir, ".");
}

static bool config_path(char *buf, size_t cap)
{
    char dir[PLAT_PATH_MAX];
    if (!plat_config_dir(dir, sizeof dir))
        return false;
    return plat_path_join(buf, cap, dir, CONFIG_LEAF);
}

bool cg_settings_load(CgSettings *s)
{
    cg_settings_default(s);

    char path[PLAT_PATH_MAX];
    if (!config_path(path, sizeof path))
        return false;
    FILE *f = fopen(path, "r");
    if (!f)
        return false;

    char line[PLAT_PATH_MAX + 64];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = '\0';
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        const char *k = line, *v = eq + 1;

        if (strcmp(k, "dark") == 0)
            s->dark = atoi(v) != 0;
        else if (strcmp(k, "win_w") == 0)
            s->win_w = atoi(v);
        else if (strcmp(k, "win_h") == 0)
            s->win_h = atoi(v);
        else if (strcmp(k, "last_port") == 0)
            snprintf(s->last_port, sizeof s->last_port, "%s", v);
        else if (strcmp(k, "last_file") == 0)
            snprintf(s->last_file, sizeof s->last_file, "%s", v);
        else if (strcmp(k, "file_dir") == 0 && *v)
            snprintf(s->file_dir, sizeof s->file_dir, "%s", v);
    }
    fclose(f);
    if (s->win_w < 0 || s->win_w > 20000 || s->win_h < 0 || s->win_h > 20000)
        s->win_w = s->win_h = 0;
    return true;
}

bool cg_settings_save(const CgSettings *s)
{
    char path[PLAT_PATH_MAX];
    if (!config_path(path, sizeof path))
        return false;
    FILE *f = fopen(path, "w");
    if (!f)
        return false;
    fprintf(f, "dark=%d\n", s->dark ? 1 : 0);
    fprintf(f, "win_w=%d\n", s->win_w);
    fprintf(f, "win_h=%d\n", s->win_h);
    fprintf(f, "last_port=%s\n", s->last_port);
    fprintf(f, "last_file=%s\n", s->last_file);
    fprintf(f, "file_dir=%s\n", s->file_dir);
    return fclose(f) == 0;
}
