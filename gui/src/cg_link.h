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
 * cg_link.h - the connection to the module. One worker thread owns the serial
 * port; nothing here blocks the caller on the port.
 *
 * Threads: create and destroy from one thread (SDL_Init is not needed). Every
 * other function may be called from any thread; they only take a short mutex.
 *
 * The UI, each frame: cg_link_next_event() until it returns 0,
 * cg_link_read_monitor() until it returns less than asked, cg_link_snapshot().
 *
 * Requests return NULL when accepted, else a static string saying why not (not
 * connected, busy...). An accepted connect, upload, download, compare, erase or
 * reboot ends with exactly one event of its type, ok or not. While one of those
 * runs, every other request except disconnect and set_vars is refused.
 */
#ifndef CG_LINK_H
#define CG_LINK_H

#include "cg_mon.h" /* cg_rec, ctr_frame */
#include "ctr_link.h"

#define CG_LINK_MON_DEFAULT 32768 /* monitor records held for the UI */

typedef struct cg_link cg_link;

typedef enum {
	CG_DISCONNECTED,
	CG_CONNECTING,
	CG_CONNECTED,
	CG_LOST /* the port vanished or the module stopped answering; connect again */
} cg_state;

typedef enum {
	CG_OP_NONE, CG_OP_CONNECT, CG_OP_UPLOAD, CG_OP_DOWNLOAD, CG_OP_COMPARE, CG_OP_ERASE, CG_OP_REBOOT
} cg_op;

typedef struct {
	cg_state state;
	char port[512];      /* of the current or last connection */
	char error[256];     /* last connection or operation failure; "" none */

	/* from HELLO; valid once connected */
	int proto;
	char fw_version[64];
	uint32_t area, max_blob;

	/* Last STATUS reply. It is kept after a disconnect or loss: show it as old
	 * unless state is CG_CONNECTED and status_age_ms is small (about 250). */
	int have_status;
	uint32_t status_age_ms;
	ctr_status st;       /* running, cfg_err, in_mv[], out_state, bus[], mon_lost... */

	/* the configuration stored in the module */
	int have_config;
	uint32_t cfg_blob_len, cfg_text_len;
	uint32_t cfg_crc;    /* equals cg_compiled.blob_crc when the editor's rules are
	                      * the module's: only then do the variable names apply */
	int cfg_nvars;

	/* variable values, while polling is on and the module is running */
	int have_vars;       /* vars[0..cfg_nvars-1] hold values */
	uint32_t vars_age_ms;
	int32_t vars[CTR_MAX_VARS];

	int monitor_on, monitor_sent; /* as acknowledged by the module */
	uint32_t mon_dropped;         /* records lost here because the UI was slow; those
	                               * the module lost are st.mon_lost */

	cg_op op;            /* operation running or about to */
	int progress;        /* of an upload, download or compare: 0..100 */
} cg_snapshot;

typedef enum {
	CG_EV_CONNECT = 1,  /* a connect finished */
	CG_EV_DISCONNECTED, /* after cg_link_disconnect() */
	CG_EV_LOST,         /* the connection was lost */
	CG_EV_UPLOAD,
	CG_EV_DOWNLOAD,     /* ok: data is the rule text */
	CG_EV_COMPARE,      /* ok: compare says how */
	CG_EV_ERASE,
	CG_EV_REBOOT,       /* the port is closed afterwards */
	CG_EV_SEND,         /* one per accepted frame */
	CG_EV_MONITOR       /* only when switching the monitor failed */
} cg_event_type;

typedef enum {
	CG_CMP_SAME,       /* rules and text are what is in the editor */
	CG_CMP_SAME_RULES, /* the compiled rules match; the text differs or is not stored */
	CG_CMP_DIFFERENT,
	CG_CMP_EMPTY       /* the module holds no configuration */
} cg_compare;

typedef struct {
	cg_event_type type;
	int ok;
	char text[256];     /* a sentence for the user */
	char *data;         /* CG_EV_DOWNLOAD: malloc'd, NUL terminated, else NULL */
	size_t data_len;
	cg_compare compare; /* CG_EV_COMPARE */
	int rule;           /* CG_EV_UPLOAD refused: index of the faulty rule, else -1 */
} cg_event;

/* Starts the worker. mon_capacity: records buffered for the UI, 0 for the
 * default. NULL on failure. */
cg_link *cg_link_create(int mon_capacity);
/* Cancels what is running, closes the port, joins the worker. May take a moment
 * if a port is just being opened. NULL is allowed. */
void cg_link_destroy(cg_link *l);

/* path: from cg_ports_list() or typed by the user. It is copied. */
const char *cg_link_connect(cg_link *l, const char *path);
/* Always accepted. Cancels a running operation (its event says "cancelled"; a
 * cancelled upload leaves the module without a configuration). */
const char *cg_link_disconnect(cg_link *l);

/* blob: cg_compiled.blob / blob_len; text: the rule text it came from. Both are
 * copied. Text too large for the module is left out and the event says so. */
const char *cg_link_upload(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, size_t text_len);
const char *cg_link_download(cg_link *l);
const char *cg_link_compare(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, size_t text_len);
const char *cg_link_erase(cg_link *l);
const char *cg_link_reboot(cg_link *l);

/* Monitor off, or on with (sent != 0) or without the frames the module sends. */
const char *cg_link_monitor(cg_link *l, int on, int sent);
/* f->bus, flags (CTR_FF_EXT, CTR_FF_RTR), dlc, id, data. */
const char *cg_link_send(cg_link *l, const ctr_frame *f);
/* Whether to read the variables with each status poll. Kept across connections. */
void cg_link_set_vars_polling(cg_link *l, int on);

void cg_link_snapshot(cg_link *l, cg_snapshot *s);

/* 1 and fills *ev, or 0. Call cg_event_free() on each event taken. */
int cg_link_next_event(cg_link *l, cg_event *ev);
void cg_event_free(cg_event *ev);

/* Takes up to max monitor records, oldest first; returns how many. When the
 * buffer is full new records are dropped and counted in mon_dropped. */
int cg_link_read_monitor(cg_link *l, cg_rec *out, int max);

#endif
