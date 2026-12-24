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
#include "cg_sim.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
	cg_sim *s;
	ctr_simrun run;
	int rows_cap, pins_cap;
	int cur;         /* row of the input frame being handled, or -1 */
	int pin_start;   /* first pin change not yet given to a row */
	int failed;      /* out of memory */
} simctx;

static cg_sim_row *add_row(simctx *c, long long t_us)
{
	cg_sim *s = c->s;
	if (c->failed || s->nrows == CG_SIM_MAX_ROWS) { s->truncated = 1; return NULL; }
	if (s->nrows == c->rows_cap) {
		int cap = c->rows_cap ? c->rows_cap * 2 : 256;
		cg_sim_row *p = realloc(s->rows, (size_t)cap * sizeof *p);
		if (!p) { c->failed = 1; return NULL; }
		s->rows = p;
		c->rows_cap = cap;
	}
	cg_sim_row *r = &s->rows[s->nrows++];
	memset(r, 0, sizeof *r);
	r->t_us = t_us;
	r->first_pin = c->pin_start;
	return r;
}

/* Gives the pending output changes to r. */
static void take_pins(simctx *c, cg_sim_row *r)
{
	r->first_pin = c->pin_start;
	r->npin = c->s->npins - c->pin_start;
	c->pin_start = c->s->npins;
}

static void on_tx(void *ctx, uint32_t now_ms, const ctr_frame *f)
{
	simctx *c = ctx;
	(void)now_ms;
	cg_sim_row *r = c->cur >= 0 ? &c->s->rows[c->cur] : add_row(c, ctr_simrun_us(&c->run));
	if (!r) return;
	if (!r->has_in) r->flags |= CG_SIM_GENERATED;
	r->has_out = 1;
	r->out = *f;
	take_pins(c, r);
	c->s->n_out++;
}

static void on_pin(void *ctx, uint32_t now_ms, int n, int on)
{
	simctx *c = ctx;
	cg_sim *s = c->s;
	(void)now_ms;
	if (c->failed) return;
	if (s->npins == c->pins_cap) {
		int cap = c->pins_cap ? c->pins_cap * 2 : 64;
		cg_sim_pin *p = realloc(s->pins, (size_t)cap * sizeof *p);
		if (!p) { c->failed = 1; return; }
		s->pins = p;
		c->pins_cap = cap;
	}
	s->pins[s->npins].n = (uint8_t)n;
	s->pins[s->npins].on = (uint8_t)on;
	s->npins++;
}

/* Output changes with no frame to travel with get a row of their own. */
static void flush_pins(simctx *c, long long t_us)
{
	if (c->s->npins == c->pin_start) return;
	cg_sim_row *r = add_row(c, t_us);
	if (r) take_pins(c, r);
	else c->pin_start = c->s->npins;
}

static int same_frame(const ctr_frame *a, const ctr_frame *b)
{
	if (a->id != b->id || a->flags != b->flags || a->dlc != b->dlc) return 0;
	return (a->flags & CTR_FF_RTR) || !memcmp(a->data, b->data, a->dlc);
}

int cg_sim_run(cg_sim *s, const uint8_t *blob, const cg_log *log, const int32_t in_mv[CTR_NIN],
               char *err, size_t errsz)
{
	memset(s, 0, sizeof *s);
	s->skipped = log->skipped;
	s->truncated = log->truncated;
	if (!log->n) { snprintf(err, errsz, "the log holds no frames for these interfaces"); return -1; }
	simctx *c = calloc(1, sizeof *c);
	if (!c) { snprintf(err, errsz, "out of memory"); return -1; }
	c->s = s;
	c->cur = -1;
	ctr_simrun_cb cb = {on_tx, on_pin, c};
	ctr_simrun_init(&c->run, blob, in_mv, &cb);
	ctr_simrun_to(&c->run, log->e[0].t_us);

	for (int i = 0; i < log->n && !c->failed; i++) {
		const cg_logent *e = &log->e[i];
		/* one millisecond at a time, so that each timed frame and output change
		 * can be put in its own row; ctr_simrun_to does the same steps */
		while (c->run.now_ms < (uint32_t)(CG_SIM_MAX_MS) && ctr_simrun_us(&c->run) + 1000 <= e->t_us &&
		       s->nrows < CG_SIM_MAX_ROWS) {
			long long next = ctr_simrun_us(&c->run) + 1000;
			ctr_simrun_to(&c->run, next);
			flush_pins(c, next);
		}
		if (ctr_simrun_us(&c->run) + 1000 <= e->t_us) { s->truncated = 1; break; }

		cg_sim_row *r = add_row(c, ctr_simrun_us(&c->run));
		if (!r) break;
		r->has_in = 1;
		r->in = e->f;
		c->cur = s->nrows - 1;
		s->n_in++;
		ctr_simrun_rx(&c->run, &e->f);
		r = &s->rows[c->cur];
		c->cur = -1;
		if (r->has_out) r->flags = same_frame(&r->in, &r->out) ? CG_SIM_UNCHANGED : CG_SIM_CHANGED;
		else {
			r->flags = CG_SIM_DROPPED;
			if (!ctr_bitrate(blob, e->f.bus)) r->flags |= CG_SIM_BUS_OFF;
			take_pins(c, r);
		}
	}
	s->passed = c->run.eng.n_fwd;
	s->ruled = c->run.eng.n_rewritten;
	s->dropped = c->run.eng.n_drop;
	s->generated = c->run.eng.n_generated;
	int failed = c->failed;
	free(c);
	if (failed) {
		snprintf(err, errsz, "out of memory");
		cg_sim_free(s);
		return -1;
	}
	return 0;
}

void cg_sim_free(cg_sim *s)
{
	free(s->rows);
	free(s->pins);
	memset(s, 0, sizeof *s);
}

static void print_frame(FILE *f, long long us, const char *iface, const ctr_frame *fr, const char *mark)
{
	char txt[40];
	format_frame_text(fr, txt);
	fprintf(f, "%s(%lld.%06lld) %s %s\n", mark, us / 1000000, us % 1000000, iface, txt);
}

void cg_sim_print(const cg_sim *s, FILE *f, const char *iface_a, const char *iface_b, int all)
{
	const char *iface[2] = {iface_a ? iface_a : "can0", iface_b ? iface_b : "can1"};
	for (int i = 0; i < s->nrows; i++) {
		const cg_sim_row *r = &s->rows[i];
		long long us = r->t_us;
		if (all && r->has_in) print_frame(f, us, iface[r->in.bus], &r->in, "< ");
		for (int k = 0; k < r->npin; k++) {
			const cg_sim_pin *p = &s->pins[r->first_pin + k];
			fprintf(f, "(%lld.%06lld) out%d %s\n", us / 1000000, us % 1000000, p->n + 1, p->on ? "on" : "off");
		}
		if (r->has_out) print_frame(f, us, iface[r->out.bus], &r->out, "");
	}
}
