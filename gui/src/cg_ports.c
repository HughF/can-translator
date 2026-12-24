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
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE /* realpath */
#endif
#include "cg_ports.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ttyACM2 before ttyACM10, COM3 before COM12. */
static int natural_cmp(const char *a, const char *b)
{
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			char *ea, *eb;
			unsigned long x = strtoul(a, &ea, 10), y = strtoul(b, &eb, 10);
			if (x != y) return x < y ? -1 : 1;
			a = ea;
			b = eb;
		} else {
			if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
			a++;
			b++;
		}
	}
	return (unsigned char)*a - (unsigned char)*b;
}

static int port_cmp(const void *a, const void *b)
{
	const cg_port *x = a, *y = b;
	if (x->is_module != y->is_module) return y->is_module - x->is_module;
	return natural_cmp(x->path, y->path);
}

static int add(cg_port *out, int n, int max, const char *path, const char *label)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(out[i].path, path)) return n;
	if (n >= max || strlen(path) >= CG_PORT_PATH) return n;
	cg_port *p = &out[n];
	memcpy(p->path, path, strlen(path) + 1);
	snprintf(p->label, sizeof p->label, "%.*s", CG_PORT_LABEL - 1, label);
	p->is_module = strstr(label, "CAN_Translator") || strstr(label, "CAN Translator");
	return n + 1;
}

#ifdef _WIN32
#include <windows.h>

int cg_ports_list(cg_port *out, int max)
{
	HKEY key;
	int n = 0;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) != ERROR_SUCCESS)
		return 0; /* the key does not exist when there are no ports */
	for (DWORD i = 0;; i++) {
		char name[256], data[256];
		DWORD nl = sizeof name, dl = sizeof data - 1, type = 0;
		LONG r = RegEnumValueA(key, i, name, &nl, NULL, &type, (BYTE *)data, &dl);
		if (r == ERROR_MORE_DATA) continue;
		if (r != ERROR_SUCCESS) break;
		if (type != REG_SZ) continue;
		data[dl] = 0;
		n = add(out, n, max, data, data);
	}
	RegCloseKey(key);
	qsort(out, (size_t)n, sizeof *out, port_cmp);
	return n;
}

#else
#include <dirent.h>
#include <limits.h>

/* Adds dir/name for every name that starts with one of the prefixes (any name
 * when prefixes is NULL), following symlinks. */
static int scan(cg_port *out, int n, int max, const char *dir, const char *const *prefixes)
{
	DIR *d = opendir(dir);
	if (!d) return n;
	struct dirent *e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		int hit = !prefixes;
		for (int i = 0; prefixes && prefixes[i]; i++)
			if (!strncmp(e->d_name, prefixes[i], strlen(prefixes[i]))) hit = 1;
		if (!hit) continue;
		char path[CG_PORT_PATH], real[PATH_MAX];
		if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= sizeof path) continue;
		if (!realpath(path, real)) continue;
		n = add(out, n, max, real, e->d_name);
	}
	closedir(d);
	return n;
}

int cg_ports_scan(const char *dev_dir, cg_port *out, int max)
{
	int n = 0;
#ifdef __APPLE__
	static const char *const names[] = {"cu.usbmodem", "cu.usbserial", NULL};
#else
	static const char *const names[] = {"ttyACM", "ttyUSB", NULL};
	char by_id[CG_PORT_PATH];
	/* first, so that these ports get the descriptive label */
	snprintf(by_id, sizeof by_id, "%s/serial/by-id", dev_dir);
	n = scan(out, n, max, by_id, NULL);
#endif
	n = scan(out, n, max, dev_dir, names);
	qsort(out, (size_t)n, sizeof *out, port_cmp);
	return n;
}

int cg_ports_list(cg_port *out, int max) { return cg_ports_scan("/dev", out, max); }
#endif
