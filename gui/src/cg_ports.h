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
 * See the GNU General Public License for details.
 */
/*
 * cg_ports.h - which serial ports are there?
 *
 * One short pass over /dev (Linux, macOS) or one registry key (Windows), with no
 * port opened: cheap enough to call once a second on the UI thread. No state, so
 * any thread may call it. cg_link_connect() also takes any other path the user
 * types (the simulator's pty link, for one).
 */
#ifndef CG_PORTS_H
#define CG_PORTS_H

#define CG_PORT_PATH  512
#define CG_PORT_LABEL 256

typedef struct {
	char path[CG_PORT_PATH];   /* what to give cg_link_connect() */
	char label[CG_PORT_LABEL]; /* what to show: the /dev/serial/by-id name when there is one */
	int is_module;             /* the OS names it as a CAN translator (Linux only) */
} cg_port;

/* Fills out[] with up to max ports, modules first, then by path. Returns the count. */
int cg_ports_list(cg_port *out, int max);

#ifndef _WIN32
/* The same, looking under dev_dir instead of /dev (for the tests). */
int cg_ports_scan(const char *dev_dir, cg_port *out, int max);
#endif

#endif
