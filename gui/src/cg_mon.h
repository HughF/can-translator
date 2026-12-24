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
 * cg_mon.h - what the Monitor page shows, built from monitor records: the table
 * of IDs, the trace of recent frames, and candump -L log files.
 *
 * No SDL, no threads: the caller (the UI) feeds it records it drained with
 * cg_link_read_monitor() and reads it on the same thread. Two clocks are used:
 * cg_rec.ts_ms is the module's clock (periods, trace, log files); host_ms,
 * passed to cg_mon_add(), is the caller's clock (highlighting and staleness).
 */
#ifndef CG_MON_H
#define CG_MON_H

#include "ctr_simrun.h"
#include <stddef.h>
#include <stdint.h>

#define CG_MON_MAX_ROWS 2048
#define CG_MON_TRACE    20000

typedef struct {
	uint32_t ts_ms;  /* module time */
	uint8_t tx;      /* 1: sent by the module, 0: received */
	ctr_frame f;     /* f.bus 0 = a, 1 = b */
} cg_rec;

typedef struct {
	uint32_t id;
	uint8_t bus, ext, tx;       /* sent frames get rows of their own */
	uint8_t rtr, dlc, data[8];  /* of the last frame */
	uint32_t count;
	uint32_t last_ts_ms;        /* module time of the last frame */
	float period_ms;            /* smoothed interval; 0 until two frames seen */
	uint64_t last_host_ms;      /* when the last frame was added */
	uint64_t changed_ms[8];     /* host_ms at which the byte last changed; 0 never */
} cg_row;

typedef struct cg_mon cg_mon;

cg_mon *cg_mon_new(void);  /* NULL when out of memory */
void cg_mon_free(cg_mon *m);

/* Forget everything: table and trace (the pause state is kept). */
void cg_mon_clear(cg_mon *m);
void cg_mon_add(cg_mon *m, const cg_rec *r, uint64_t host_ms);

/* ---- table: kept sorted by bus, ID width, ID, direction ------------ */

int cg_mon_rows(const cg_mon *m);
const cg_row *cg_mon_row(const cg_mon *m, int i); /* valid until the next add */
uint32_t cg_mon_rows_dropped(const cg_mon *m);    /* frames of IDs beyond CG_MON_MAX_ROWS */

/* ---- filter -------------------------------------------------------- */

typedef struct {
	int bus;          /* -1 both, 0 a, 1 b */
	uint32_t lo, hi;  /* ID range; lo 0, hi 0xFFFFFFFF for all */
} cg_filter;

/* Parses the ID box: "" all, "280" one ID, "200-2FF" a range (hex, 0x optional).
 * 0 on success; -1 and the filter matches all IDs. f->bus is set to -1. */
int cg_filter_parse(const char *text, cg_filter *f);
int cg_filter_match(const cg_filter *f, int bus, uint32_t id); /* NULL filter matches all */

/* ---- trace: the last CG_MON_TRACE frames --------------------------- */

/* While paused nothing is added to the trace; the table still updates. */
void cg_mon_set_paused(cg_mon *m, int paused);
int cg_mon_paused(const cg_mon *m);
void cg_mon_trace_clear(cg_mon *m);
int cg_mon_trace_len(const cg_mon *m);
const cg_rec *cg_mon_trace_get(const cg_mon *m, int i); /* 0 = oldest */

/* Frames of the trace that pass the filter, for drawing a window of them: skips
 * the newest skip matches, then fills out[] with up to max, oldest first.
 * Returns how many. *total (may be NULL) gets the number of matches. */
int cg_mon_trace_window(const cg_mon *m, const cg_filter *f, int skip, const cg_rec **out, int max, int *total);

/* ---- log files ----------------------------------------------------- */

/* One line in the form "cantr monitor" prints and "cantr sim" reads, without
 * the newline: "(12.345000) can0 123#1122 T". out: at least 64 bytes. */
void cg_mon_format(const cg_rec *r, char *out, size_t cap);

/* Saves the trace (f may be NULL: all of it). 0 on success. */
int cg_mon_save(const cg_mon *m, const char *path, const cg_filter *f, char *err, size_t errsz);

typedef struct {
	long long t_us;
	ctr_frame f; /* f.bus from the interface name */
	int line;    /* line number in the file */
} cg_logent;

typedef struct {
	cg_logent *e; /* owned by the cg_log: cg_log_free() */
	int n;
	int skipped;  /* unreadable lines and other interfaces (T lines are not counted) */
	int truncated;/* more than CG_LOG_MAX frames */
} cg_log;

#define CG_LOG_MAX 1000000

/* Loads a log, the same way "cantr sim" reads it: frames marked T are left out,
 * iface_a / iface_b (NULL: "can0" / "can1") give the buses. 0 on success. *log
 * is overwritten (free an earlier one first). A large file takes a moment. */
int cg_log_load(cg_log *log, const char *path, const char *iface_a, const char *iface_b, char *err, size_t errsz);
void cg_log_free(cg_log *log);

#endif
