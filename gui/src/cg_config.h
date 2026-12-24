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
 * cg_config.h - per-user settings, remembered between runs
 *
 * Where the program was left: theme, window size, last port and last file.
 * Stored as key=value lines in settings.conf under plat_config_dir().
 */
#ifndef CG_CONFIG_H
#define CG_CONFIG_H

#include <stdbool.h>
#include "plat.h"

typedef struct {
    bool dark;
    int  win_w, win_h;                  /* unscaled; 0: the default size */
    char last_port[PLAT_PATH_MAX];
    char last_file[PLAT_PATH_MAX];      /* the last .ctr file            */
    char file_dir[PLAT_PATH_MAX];       /* where the browser starts      */
} CgSettings;

void cg_settings_default(CgSettings *s);
bool cg_settings_load(CgSettings *s);
bool cg_settings_save(const CgSettings *s);

#endif /* CG_CONFIG_H */
