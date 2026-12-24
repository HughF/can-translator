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
#include "cg_mon.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct cg_mon {
	cg_row rows[CG_MON_MAX_ROWS];
	int nrows;
	uint32_t rows_dropped;
	cg_rec trace[CG_MON_TRACE];
	int head, len; /* head: where the next frame goes */
	int paused;
};

cg_mon *cg_mon_new(void) { return calloc(1, sizeof(cg_mon)); }
void cg_mon_free(cg_mon *m) { free(m); }

void cg_mon_clear(cg_mon *m)
{
	m->nrows = 0;
	m->rows_dropped = 0;
	m->head = m->len = 0;
}

static uint64_t row_key(int bus, int ext, uint32_t id, int tx)
{
	return (uint64_t)bus << 40 | (uint64_t)ext << 36 | (uint64_t)id << 1 | (uint64_t)tx;
}

void cg_mon_add(cg_mon *m, const cg_rec *r, uint64_t host_ms)
{
	if (!host_ms) host_ms = 1;
	if (!m->paused) {
		m->trace[m->head] = *r;
		m->head = (m->head + 1) % CG_MON_TRACE;
		if (m->len < CG_MON_TRACE) m->len++;
	}

	int ext = (r->f.flags & CTR_FF_EXT) != 0, tx = r->tx != 0;
	uint64_t key = row_key(r->f.bus, ext, r->f.id, tx);
	int lo = 0, hi = m->nrows;
	while (lo < hi) {
		int mid = (lo + hi) / 2;
		const cg_row *q = &m->rows[mid];
		if (row_key(q->bus, q->ext, q->id, q->tx) < key) lo = mid + 1; else hi = mid;
	}
	cg_row *q = &m->rows[lo];
	int fresh = lo == m->nrows || row_key(q->bus, q->ext, q->id, q->tx) != key;
	if (fresh) {
		if (m->nrows == CG_MON_MAX_ROWS) { m->rows_dropped++; return; }
		memmove(q + 1, q, (size_t)(m->nrows - lo) * sizeof *q);
		m->nrows++;
		memset(q, 0, sizeof *q);
		q->id = r->f.id;
		q->bus = r->f.bus;
		q->ext = (uint8_t)ext;
		q->tx = (uint8_t)tx;
	} else {
		/* a step backwards means the module restarted: ignore that interval */
		uint32_t dt = r->ts_ms - q->last_ts_ms;
		if (dt < 0x80000000u)
			q->period_ms = q->period_ms == 0 ? (float)dt : q->period_ms + ((float)dt - q->period_ms) / 8;
		for (int i = 0; i < 8; i++) {
			int was = i < q->dlc ? q->data[i] : -1, is = i < r->f.dlc ? r->f.data[i] : -1;
			if (is >= 0 && was != is) q->changed_ms[i] = host_ms;
		}
	}
	q->count++;
	q->rtr = (r->f.flags & CTR_FF_RTR) != 0;
	q->dlc = r->f.dlc > 8 ? 8 : r->f.dlc;
	memcpy(q->data, r->f.data, 8);
	q->last_ts_ms = r->ts_ms;
	q->last_host_ms = host_ms;
}

int cg_mon_rows(const cg_mon *m) { return m->nrows; }
const cg_row *cg_mon_row(const cg_mon *m, int i) { return i >= 0 && i < m->nrows ? &m->rows[i] : NULL; }
uint32_t cg_mon_rows_dropped(const cg_mon *m) { return m->rows_dropped; }

static const char *hex_id(const char *s, uint32_t *v)
{
	while (isspace((unsigned char)*s)) s++;
	if (!isxdigit((unsigned char)*s)) return NULL;
	char *e;
	unsigned long x = strtoul(s, &e, 16);
	if (x > 0x1FFFFFFF) return NULL;
	*v = (uint32_t)x;
	while (isspace((unsigned char)*e)) e++;
	return e;
}

int cg_filter_parse(const char *text, cg_filter *f)
{
	f->bus = -1;
	f->lo = 0;
	f->hi = 0xFFFFFFFFu;
	while (isspace((unsigned char)*text)) text++;
	if (!*text) return 0;
	uint32_t lo, hi;
	const char *p = hex_id(text, &lo);
	if (!p) return -1;
	hi = lo;
	if (*p == '-') p = hex_id(p + 1, &hi);
	if (!p || *p || hi < lo) return -1;
	f->lo = lo;
	f->hi = hi;
	return 0;
}

int cg_filter_match(const cg_filter *f, int bus, uint32_t id)
{
	return !f || ((f->bus < 0 || f->bus == bus) && id >= f->lo && id <= f->hi);
}

void cg_mon_set_paused(cg_mon *m, int paused) { m->paused = paused != 0; }
int cg_mon_paused(const cg_mon *m) { return m->paused; }
void cg_mon_trace_clear(cg_mon *m) { m->head = m->len = 0; }
int cg_mon_trace_len(const cg_mon *m) { return m->len; }

const cg_rec *cg_mon_trace_get(const cg_mon *m, int i)
{
	if (i < 0 || i >= m->len) return NULL;
	return &m->trace[(m->head - m->len + i + CG_MON_TRACE) % CG_MON_TRACE];
}

int cg_mon_trace_window(const cg_mon *m, const cg_filter *f, int skip, const cg_rec **out, int max, int *total)
{
	int n = 0, matches = 0;
	for (int i = m->len - 1; i >= 0; i--) {
		const cg_rec *r = cg_mon_trace_get(m, i);
		if (!cg_filter_match(f, r->f.bus, r->f.id)) continue;
		if (matches >= skip && n < max) out[n++] = r;
		matches++;
		if (n == max && !total) break;
	}
	for (int i = 0; i < n / 2; i++) {
		const cg_rec *t = out[i];
		out[i] = out[n - 1 - i];
		out[n - 1 - i] = t;
	}
	if (total) *total = matches;
	return n;
}

void cg_mon_format(const cg_rec *r, char *out, size_t cap)
{
	char txt[40];
	format_frame_text(&r->f, txt);
	snprintf(out, cap, "(%u.%03u000) can%d %s%s", r->ts_ms / 1000, r->ts_ms % 1000, r->f.bus, txt, r->tx ? " T" : "");
}

int cg_mon_save(const cg_mon *m, const char *path, const cg_filter *f, char *err, size_t errsz)
{
	/* "wb": LF line ends everywhere, which the T mark needs */
	FILE *fp = fopen(path, "wb");
	if (!fp) { snprintf(err, errsz, "cannot write %s: %s", path, strerror(errno)); return -1; }
	int ok = 1;
	for (int i = 0; ok && i < m->len; i++) {
		const cg_rec *r = cg_mon_trace_get(m, i);
		char line[96];
		if (!cg_filter_match(f, r->f.bus, r->f.id)) continue;
		cg_mon_format(r, line, sizeof line);
		ok = fprintf(fp, "%s\n", line) > 0;
	}
	if (fclose(fp)) ok = 0;
	if (!ok) { snprintf(err, errsz, "writing %s failed", path); return -1; }
	return 0;
}

int cg_log_load(cg_log *log, const char *path, const char *iface_a, const char *iface_b, char *err, size_t errsz)
{
	memset(log, 0, sizeof *log);
	if (!iface_a) iface_a = "can0";
	if (!iface_b) iface_b = "can1";
	/* text mode, as cantr sim: the two must read a file alike */
	FILE *f = fopen(path, "r");
	if (!f) { snprintf(err, errsz, "cannot open %s: %s", path, strerror(errno)); return -1; }
	char line[CTR_LOG_LINE], name[32];
	int lineno = 0, cap = 0;
	while (fgets(line, sizeof line, f)) {
		cg_logent e;
		lineno++;
		int k = ctr_log_parse_line(line, &e.t_us, name, &e.f);
		if (k == CTR_LOG_SKIP) continue;
		if (k == CTR_LOG_BAD) { log->skipped++; continue; }
		if (!strcmp(name, iface_a)) e.f.bus = 0;
		else if (!strcmp(name, iface_b)) e.f.bus = 1;
		else { log->skipped++; continue; }
		e.line = lineno;
		if (log->n == CG_LOG_MAX) { log->truncated = 1; break; }
		if (log->n == cap) {
			cap = cap ? cap * 2 : 256;
			cg_logent *p = realloc(log->e, (size_t)cap * sizeof *p);
			if (!p) {
				snprintf(err, errsz, "out of memory");
				fclose(f);
				cg_log_free(log);
				return -1;
			}
			log->e = p;
		}
		log->e[log->n++] = e;
	}
	int bad = ferror(f);
	fclose(f);
	if (bad) { snprintf(err, errsz, "cannot read %s", path); cg_log_free(log); return -1; }
	return 0;
}

void cg_log_free(cg_log *log)
{
	free(log->e);
	memset(log, 0, sizeof *log);
}
