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
 * cg_sim.h - run a loaded log through compiled rules on the PC, with the same
 * code "cantr sim" uses (host/ctr_simrun.c).
 *
 * cg_sim_run() is a plain function with no shared state; it runs on the calling
 * thread. Time grows with the length of the log in simulated time, so it is
 * capped at CG_SIM_MAX_MS and CG_SIM_MAX_ROWS.
 */
#ifndef CG_SIM_H
#define CG_SIM_H

#include "cg_mon.h"
#include <stdio.h>

#define CG_SIM_MAX_MS   3600000u /* one hour of log */
#define CG_SIM_MAX_ROWS 200000

enum {
	CG_SIM_UNCHANGED = 1, /* input forwarded as it was (to the other bus) */
	CG_SIM_CHANGED   = 2, /* input forwarded altered */
	CG_SIM_DROPPED   = 4, /* input not forwarded */
	CG_SIM_GENERATED = 8, /* no input: sent by an "every" rule */
	CG_SIM_BUS_OFF   = 16 /* with DROPPED: the input's bus has no bit rate */
};
/* A row with flags 0 and no frames carries only output changes made by a timed
 * rule that then skipped. */

typedef struct {
	uint8_t n;  /* 0 = out1, 1 = out2 */
	uint8_t on;
} cg_sim_pin;

typedef struct {
	long long t_us;        /* on the log's clock, to the millisecond */
	uint8_t has_in, has_out, flags;
	ctr_frame in, out;     /* out.bus says where it was sent */
	int first_pin, npin;   /* output changes, in cg_sim.pins; they happen before out */
} cg_sim_row;

typedef struct {
	cg_sim_row *rows; /* owned: cg_sim_free() */
	int nrows;
	cg_sim_pin *pins;
	int npins;
	/* totals */
	uint32_t n_in, n_out, passed, ruled, dropped, generated;
	int skipped;      /* copied from the log */
	int truncated;    /* a cap was reached: the totals cover only what is listed */
} cg_sim;

/* Runs log through blob (cg_compiled.blob) with the given input voltages in
 * millivolts (in1, in2, vin; cantr's defaults are 0, 0, 13800). *s is
 * overwritten. 0 on success, else -1 and a message in err. */
int cg_sim_run(cg_sim *s, const uint8_t *blob, const cg_log *log, const int32_t in_mv[CTR_NIN],
               char *err, size_t errsz);
void cg_sim_free(cg_sim *s);

/* Writes the result exactly as "cantr sim" prints it on stdout (all: as --all). */
void cg_sim_print(const cg_sim *s, FILE *f, const char *iface_a, const char *iface_b, int all);

#endif
