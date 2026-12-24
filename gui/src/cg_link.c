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
#define _DEFAULT_SOURCE /* S_ISCHR */
#endif
#include "cg_link.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <errno.h>
#include <sys/stat.h>
#endif

#define POLL_MS      250 /* STATUS interval */
#define REPLY_MS     250 /* per try of an ordinary command: 3 tries = lost after 750 ms */
#define TRIES        3
#define BUSY_MISSES  8   /* polls a module that is still sending may miss before it is lost */
#define SEND_QUEUE   16
#define EVENT_MAX    256

typedef struct evnode {
	cg_event ev;
	struct evnode *next;
} evnode;

struct cg_link {
	SDL_Thread *thread;
	SDL_mutex *mutex;
	SDL_cond *wake;
	SDL_atomic_t abort; /* make the worker's current transaction give up */

	/* ---- guarded by mutex ---- */
	int quit, want_disconnect;
	cg_op pending, current;
	cg_snapshot snap; /* the age fields are filled in by cg_link_snapshot() */
	uint64_t status_at, vars_at;
	char connect_path[512];
	uint8_t *up_blob; /* argument of upload / compare */
	uint32_t up_blob_len;
	char *up_text;
	uint32_t up_text_len;
	int mon_want, vars_poll; /* mon_want: module's mode byte */
	ctr_frame send_q[SEND_QUEUE];
	int send_head, send_n;
	evnode *ev_first, *ev_last;
	int ev_n;
	cg_rec *mon;
	int mon_cap, mon_head, mon_n;

	/* ---- worker only ---- */
	ctr_link lk;
	int dead;   /* the connection is to be declared lost */
	int misses; /* STATUS polls without a reply */
	int mon_applied;
	uint32_t mon_packets_at; /* serial_ms() of the last monitor record */
	uint64_t next_poll;
};

static void lock(cg_link *l) { SDL_LockMutex(l->mutex); }
static void unlock(cg_link *l) { SDL_UnlockMutex(l->mutex); }

/* ---- events ------------------------------------------------------------ */

/* Mutex held. Takes over data. */
static void push_event(cg_link *l, cg_event_type type, int ok, const char *text, char *data, size_t data_len,
                       cg_compare cmp, int rule)
{
	evnode *n = calloc(1, sizeof *n);
	if (!n) { free(data); return; }
	n->ev.type = type;
	n->ev.ok = ok;
	snprintf(n->ev.text, sizeof n->ev.text, "%s", text);
	n->ev.data = data;
	n->ev.data_len = data_len;
	n->ev.compare = cmp;
	n->ev.rule = rule;
	if (l->ev_last) l->ev_last->next = n; else l->ev_first = n;
	l->ev_last = n;
	if (++l->ev_n > EVENT_MAX) { /* nobody is draining */
		evnode *o = l->ev_first;
		l->ev_first = o->next;
		l->ev_n--;
		free(o->ev.data);
		free(o);
	}
}

int cg_link_next_event(cg_link *l, cg_event *ev)
{
	lock(l);
	evnode *n = l->ev_first;
	if (n) {
		l->ev_first = n->next;
		if (!l->ev_first) l->ev_last = NULL;
		l->ev_n--;
	}
	unlock(l);
	if (!n) return 0;
	*ev = n->ev;
	free(n);
	return 1;
}

void cg_event_free(cg_event *ev)
{
	free(ev->data);
	ev->data = NULL;
	ev->data_len = 0;
}

/* ---- monitor ring ------------------------------------------------------ */

static void on_monitor(void *ctx, const uint8_t *rec)
{
	cg_link *l = ctx;
	cg_rec r;
	int tx;
	ctr_mon_decode(rec, &r.ts_ms, &tx, &r.f);
	r.tx = (uint8_t)tx;
	l->mon_packets_at = serial_ms();
	lock(l);
	if (l->mon_n == l->mon_cap) l->snap.mon_dropped++;
	else l->mon[(l->mon_head + l->mon_n++) % l->mon_cap] = r;
	unlock(l);
}

int cg_link_read_monitor(cg_link *l, cg_rec *out, int max)
{
	lock(l);
	int n = l->mon_n < max ? l->mon_n : max;
	for (int i = 0; i < n; i++) out[i] = l->mon[(l->mon_head + i) % l->mon_cap];
	l->mon_head = (l->mon_head + n) % l->mon_cap;
	l->mon_n -= n;
	unlock(l);
	return n;
}

/* ---- worker: transactions ---------------------------------------------- */

static int cancelled(void *ctx) { return SDL_AtomicGet(&((cg_link *)ctx)->abort); }

/* A command whose missing reply means the connection is gone. */
static int xfer(cg_link *l, int cmd, const uint8_t *arg, unsigned n, uint8_t *reply, int *rn, int ms, int tries)
{
	int st = ctr_link_transact(&l->lk, cmd, arg, n, reply, rn, ms, tries);
	if (st == CTR_LINK_NOREPLY) l->dead = 1;
	return st;
}

static int read_chunk(cg_link *l, uint32_t at, uint8_t *out, unsigned n)
{
	int st = ctr_link_read(&l->lk, at, out, n, REPLY_MS, TRIES);
	if (st == CTR_LINK_NOREPLY) l->dead = 1;
	return st;
}

static void set_progress(cg_link *l, int pc)
{
	lock(l);
	l->snap.progress = pc;
	unlock(l);
}

/* What is stored in the module: header of the image and of the compiled rules. */
static void read_config_info(cg_link *l)
{
	uint8_t h[CTR_STORE_HDR + CTR_HDR_LEN];
	if (l->dead) return;
	int st = read_chunk(l, 0, h, sizeof h);
	if (st != CTR_ST_OK) return;
	int have = ctr_rd32(h) == CTR_STORE_MAGIC && ctr_rd32(h + 4) >= CTR_HDR_LEN &&
	           ctr_rd32(h + 4) <= CTR_MAX_BLOB && ctr_rd32(h + CTR_STORE_HDR) == CTR_MAGIC &&
	           h[CTR_STORE_HDR + 28] <= CTR_MAX_VARS;
	lock(l);
	l->snap.have_config = have;
	l->snap.cfg_blob_len = have ? ctr_rd32(h + 4) : 0;
	l->snap.cfg_text_len = have ? ctr_rd32(h + 8) : 0;
	l->snap.cfg_crc = have ? ctr_rd32(h + CTR_STORE_HDR + 12) : 0;
	l->snap.cfg_nvars = have ? h[CTR_STORE_HDR + 28] : 0;
	l->snap.have_vars = 0;
	unlock(l);
}

static void read_vars(cg_link *l)
{
	lock(l);
	int n = l->vars_poll && l->snap.have_config && l->snap.st.running ? l->snap.cfg_nvars : 0;
	if (!n) l->snap.have_vars = 0;
	unlock(l);
	int32_t v[CTR_MAX_VARS];
	uint8_t r[CTR_PKT_MAX];
	for (int i = 0; i < n; i += 48) {
		uint8_t a[2] = {(uint8_t)i, (uint8_t)(n - i > 48 ? 48 : n - i)};
		int rn = 0;
		int st = ctr_link_transact(&l->lk, CTR_CMD_VARS, a, 2, r, &rn, REPLY_MS, TRIES);
		if (st != CTR_ST_OK || rn != 4 * a[1]) return; /* a silent module shows up in the next STATUS */
		for (int k = 0; k < a[1]; k++) v[i + k] = (int32_t)ctr_rd32(r + 4 * k);
	}
	if (!n) return;
	lock(l);
	memcpy(l->snap.vars, v, (size_t)n * sizeof v[0]);
	l->snap.have_vars = 1;
	l->vars_at = SDL_GetTicks64();
	unlock(l);
}

static void poll_status(cg_link *l)
{
	uint8_t r[CTR_PKT_MAX];
	int rn = 0;
	uint32_t began = serial_ms();
	l->next_poll = SDL_GetTicks64() + POLL_MS;
	int st = ctr_link_transact(&l->lk, CTR_CMD_STATUS, NULL, 0, r, &rn, REPLY_MS, TRIES);
	if (st == CTR_LINK_NOREPLY) {
		/* A busy module can have no room for a reply: while monitor records still
		 * arrive it is given longer. */
		int alive = l->mon_applied && (int32_t)(l->mon_packets_at - began) > 0;
		if (!alive || ++l->misses >= BUSY_MISSES) l->dead = 1;
		return;
	}
	ctr_status s;
	if (st != CTR_ST_OK || ctr_status_decode(r, rn, &s)) return;
	l->misses = 0;
	lock(l);
	int reread = l->snap.have_status && (s.running != l->snap.st.running || s.cfg_err != l->snap.st.cfg_err ||
	                                     s.uptime_ms < l->snap.st.uptime_ms);
	l->snap.st = s;
	l->snap.have_status = 1;
	l->status_at = SDL_GetTicks64();
	unlock(l);
	l->mon_applied = s.monitor; /* a module that restarted has it off: it gets switched on again */
	if (reread) read_config_info(l);
}

static void publish_monitor(cg_link *l)
{
	lock(l);
	l->snap.monitor_on = (l->mon_applied & 1) != 0;
	l->snap.monitor_sent = (l->mon_applied & 2) != 0;
	unlock(l);
}

static void apply_monitor(cg_link *l, int mode)
{
	uint8_t a = (uint8_t)mode;
	int st = xfer(l, CTR_CMD_MONITOR, &a, 1, NULL, NULL, REPLY_MS, TRIES);
	if (st == CTR_ST_OK) l->mon_applied = mode;
	else if (!l->dead && st != CTR_LINK_CANCELLED) {
		char b[64];
		lock(l);
		l->mon_want = l->mon_applied;
		push_event(l, CG_EV_MONITOR, 0, ctr_link_status_text(st, b, sizeof b), NULL, 0, CG_CMP_SAME, -1);
		unlock(l);
	}
}

/* ---- worker: connection ------------------------------------------------ */

static void close_port(cg_link *l)
{
	if (l->lk.port) serial_close(l->lk.port);
	l->lk.port = NULL;
	l->mon_applied = 0;
	l->dead = 0;
	lock(l);
	l->mon_want = 0;
	l->send_n = 0;
	l->snap.monitor_on = l->snap.monitor_sent = 0;
	unlock(l);
}

static void lose(cg_link *l)
{
	close_port(l);
	lock(l);
	l->snap.state = CG_LOST;
	snprintf(l->snap.error, sizeof l->snap.error, "connection to %.180s lost: no answer from the module",
	         l->snap.port);
	push_event(l, CG_EV_LOST, 0, l->snap.error, NULL, 0, CG_CMP_SAME, -1);
	unlock(l);
}

/* The result of an operation, handed to the UI. */
typedef struct {
	cg_event_type type;
	int ok, rule;
	char text[256];
	char *data;
	size_t data_len;
	cg_compare cmp;
} result;

static void do_connect(cg_link *l, const char *path, result *res)
{
	l->misses = 0;
#ifndef _WIN32
	/* never write protocol bytes into an ordinary file somebody typed in */
	struct stat sb;
	if (stat(path, &sb)) { snprintf(res->text, sizeof res->text, "cannot open %.180s: %s", path, strerror(errno)); return; }
	if (!S_ISCHR(sb.st_mode)) { snprintf(res->text, sizeof res->text, "%.200s is not a serial port", path); return; }
#endif
	serial *port = serial_open(path);
	if (!port) {
#ifndef _WIN32
		snprintf(res->text, sizeof res->text, "cannot open %.180s: %s", path, strerror(errno));
#else
		snprintf(res->text, sizeof res->text, "cannot open %.200s (missing, or in use by another program)", path);
#endif
		return;
	}
	ctr_link_init(&l->lk, port);
	l->lk.on_monitor = on_monitor;
	l->lk.cancelled = cancelled;
	l->lk.ctx = l;

	uint8_t r[CTR_PKT_MAX];
	ctr_hello h;
	int rn = 0, st = ctr_link_transact(&l->lk, CTR_CMD_HELLO, NULL, 0, r, &rn, 300, TRIES);
	if (st == CTR_LINK_CANCELLED) { snprintf(res->text, sizeof res->text, "cancelled"); goto fail; }
	if (st != CTR_ST_OK || ctr_hello_decode(r, rn, &h)) {
		snprintf(res->text, sizeof res->text, "nothing on %.180s answers as a CAN translator", path);
		goto fail;
	}
	if (h.proto != CTR_PROTO_VERSION) {
		snprintf(res->text, sizeof res->text, "the module speaks protocol %d, this program speaks %d", h.proto,
		         CTR_PROTO_VERSION);
		goto fail;
	}
	lock(l);
	l->snap.proto = h.proto;
	memcpy(l->snap.fw_version, h.version, sizeof l->snap.fw_version);
	l->snap.area = h.area;
	l->snap.max_blob = h.max_blob;
	unlock(l);

	uint8_t off = 0; /* left on by an earlier program, perhaps */
	xfer(l, CTR_CMD_MONITOR, &off, 1, NULL, NULL, REPLY_MS, TRIES);
	read_config_info(l);
	if (!l->dead) poll_status(l);
	if (l->dead || cancelled(l)) {
		snprintf(res->text, sizeof res->text, cancelled(l) ? "cancelled" : "the module stopped answering");
		goto fail;
	}
	res->ok = 1;
	snprintf(res->text, sizeof res->text, "connected to %.180s (firmware %.32s)", path, h.version);
	return;
fail:
	close_port(l);
}

static cg_event_type event_of(cg_op op)
{
	switch (op) {
	case CG_OP_UPLOAD: return CG_EV_UPLOAD;
	case CG_OP_DOWNLOAD: return CG_EV_DOWNLOAD;
	case CG_OP_COMPARE: return CG_EV_COMPARE;
	case CG_OP_ERASE: return CG_EV_ERASE;
	case CG_OP_REBOOT: return CG_EV_REBOOT;
	default: return CG_EV_CONNECT;
	}
}

/* ---- worker: operations ------------------------------------------------ */

static void st_message(result *res, const char *what, int st)
{
	char b[64];
	snprintf(res->text, sizeof res->text, "%s: %s", what, ctr_link_status_text(st, b, sizeof b));
}

static void up_progress(void *ctx, uint32_t done, uint32_t total)
{
	set_progress(ctx, (int)((uint64_t)done * 99 / total));
}

static void do_upload(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, uint32_t text_len,
                      result *res)
{
	lock(l);
	uint32_t area = l->snap.area;
	unlock(l);
	int no_text = 0;
	if ((uint64_t)CTR_STORE_HDR + blob_len + text_len > area) { no_text = 1; text_len = 0; }
	uint32_t total = CTR_STORE_HDR + blob_len + text_len;
	uint8_t *img = malloc(total);
	if (!img) { snprintf(res->text, sizeof res->text, "out of memory"); return; }
	ctr_image_build(img, blob, blob_len, text, text_len);

	/* the erase in BEGIN and the check in COMMIT take longer; neither is repeated */
	const ctr_upload_times times = {6000, 1, REPLY_MS + 100, TRIES, 3000, 1};
	uint8_t r[CTR_PKT_MAX];
	int rn = 0, stage;
	int st = ctr_link_upload(&l->lk, img, total, &times, r, &rn, &stage, up_progress, l);
	free(img);
	if (st == CTR_LINK_NOREPLY) l->dead = 1;
	if (st == CTR_ST_OK) {
		res->ok = 1;
		set_progress(l, 100);
		snprintf(res->text, sizeof res->text, "stored %u bytes and running%s", total,
		         no_text ? " (the text did not fit: only the rules are stored)" : "");
	} else {
		st_message(res, "upload failed", st);
		if (stage == CTR_UP_COMMIT && st >= CTR_ST_VERIFY && rn >= 4) res->rule = (int16_t)ctr_rd16(r);
		if (res->rule < 0) res->rule = -1;
	}
	if (!l->dead && !cancelled(l)) {
		read_config_info(l);
		poll_status(l);
	}
}

/* Reads the stored image after its header. *img: blob then text, malloc'd.
 * Returns 1 with the lengths, 0 when nothing is stored, -1 with res->text set. */
static int read_image(cg_link *l, uint8_t **img, uint32_t *bl, uint32_t *tl, result *res)
{
	uint8_t h[CTR_STORE_HDR];
	int st = read_chunk(l, 0, h, sizeof h);
	if (st != CTR_ST_OK) { st_message(res, "reading failed", st); return -1; }
	if (ctr_rd32(h) != CTR_STORE_MAGIC) return 0;
	lock(l);
	uint32_t area = l->snap.area;
	unlock(l);
	*bl = ctr_rd32(h + 4);
	*tl = ctr_rd32(h + 8);
	if (*bl > CTR_MAX_BLOB || *tl > area || (uint64_t)CTR_STORE_HDR + *bl + *tl > area) {
		snprintf(res->text, sizeof res->text, "the stored configuration is damaged");
		return -1;
	}
	uint32_t n = *bl + *tl;
	*img = malloc((size_t)n + 1);
	if (!*img) { snprintf(res->text, sizeof res->text, "out of memory"); return -1; }
	for (uint32_t at = 0; at < n;) {
		unsigned c = n - at > CTR_LINK_CHUNK ? CTR_LINK_CHUNK : n - at;
		if ((st = read_chunk(l, CTR_STORE_HDR + at, *img + at, c)) != CTR_ST_OK) {
			st_message(res, "reading failed", st);
			free(*img);
			*img = NULL;
			return -1;
		}
		at += c;
		set_progress(l, (int)((uint64_t)at * 100 / n));
	}
	if (ctr_crc32(*img, n, 0) != ctr_rd32(h + 12)) {
		snprintf(res->text, sizeof res->text, "the stored configuration is damaged (CRC mismatch)");
		free(*img);
		*img = NULL;
		return -1;
	}
	return 1;
}

static void do_download(cg_link *l, result *res)
{
	uint8_t *img = NULL;
	uint32_t bl, tl;
	int k = read_image(l, &img, &bl, &tl, res);
	if (k == 0) snprintf(res->text, sizeof res->text, "the module holds no configuration");
	if (k <= 0) return;
	if (!tl) {
		snprintf(res->text, sizeof res->text, "the module holds rules but not their text");
		free(img);
		return;
	}
	memmove(img, img + bl, tl);
	img[tl] = 0;
	res->ok = 1;
	res->data = (char *)img;
	res->data_len = tl;
	snprintf(res->text, sizeof res->text, "read %u bytes of rule text from the module", tl);
}

static void do_compare(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, uint32_t text_len,
                       result *res)
{
	uint8_t *img = NULL;
	uint32_t bl, tl;
	int k = read_image(l, &img, &bl, &tl, res);
	if (k < 0) return;
	res->ok = 1;
	if (k == 0) {
		res->cmp = CG_CMP_EMPTY;
		snprintf(res->text, sizeof res->text, "the module holds no configuration");
		return;
	}
	if (bl != blob_len || memcmp(img, blob, bl)) {
		res->cmp = CG_CMP_DIFFERENT;
		snprintf(res->text, sizeof res->text, "the module's rules are different");
	} else if (tl != text_len || memcmp(img + bl, text, tl)) {
		res->cmp = CG_CMP_SAME_RULES;
		snprintf(res->text, sizeof res->text,
		         tl ? "the module runs the same rules; only the text differs" : "the module runs the same rules (it holds no text)");
	} else {
		res->cmp = CG_CMP_SAME;
		snprintf(res->text, sizeof res->text, "the module holds exactly this file");
	}
	free(img);
}

static void do_erase(cg_link *l, result *res)
{
	int st = xfer(l, CTR_CMD_ERASE, NULL, 0, NULL, NULL, 6000, 1);
	if (st == CTR_ST_OK) {
		res->ok = 1;
		snprintf(res->text, sizeof res->text, "configuration erased; the module is silent on both buses");
	} else st_message(res, "erase failed", st);
	if (!l->dead && !cancelled(l)) {
		read_config_info(l);
		poll_status(l);
	}
}

static void do_reboot(cg_link *l, result *res)
{
	uint32_t began = serial_ms();
	int st = ctr_link_transact(&l->lk, CTR_CMD_REBOOT, NULL, 0, NULL, NULL, 500, 1);
	/* The module resets straight after replying, and the port can close before
	 * the reply is read: an early failure means it went, silence does not. */
	if (st == CTR_LINK_NOREPLY && serial_ms() - began < 400) st = CTR_ST_OK;
	if (st == CTR_LINK_NOREPLY) l->dead = 1;
	if (st == CTR_ST_OK) {
		res->ok = 1;
		snprintf(res->text, sizeof res->text, "the module is restarting; connect again when its port is back");
	} else st_message(res, "reboot failed", st);
}

static void run_op(cg_link *l, cg_op op)
{
	result res;
	memset(&res, 0, sizeof res);
	res.type = event_of(op);
	res.rule = -1;

	/* take over the arguments */
	lock(l);
	char path[sizeof l->connect_path];
	memcpy(path, l->connect_path, sizeof path);
	uint8_t *blob = l->up_blob;
	char *text = l->up_text;
	uint32_t blob_len = l->up_blob_len, text_len = l->up_text_len;
	l->up_blob = NULL;
	l->up_text = NULL;
	unlock(l);

	switch (op) {
	case CG_OP_CONNECT: do_connect(l, path, &res); break;
	case CG_OP_UPLOAD: do_upload(l, blob, blob_len, text, text_len, &res); break;
	case CG_OP_DOWNLOAD: do_download(l, &res); break;
	case CG_OP_COMPARE: do_compare(l, blob, blob_len, text, text_len, &res); break;
	case CG_OP_ERASE: do_erase(l, &res); break;
	case CG_OP_REBOOT: do_reboot(l, &res); break;
	default: break;
	}
	free(blob);
	free(text);

	if (op == CG_OP_REBOOT && res.ok) close_port(l);
	int lost = op != CG_OP_CONNECT && l->dead;

	lock(l);
	if (op == CG_OP_CONNECT) l->snap.state = res.ok ? CG_CONNECTED : CG_DISCONNECTED;
	if (op == CG_OP_REBOOT && res.ok) l->snap.state = CG_DISCONNECTED;
	unlock(l);
	/* close and mark lost before the operation stops counting as running */
	if (lost) lose(l);
	lock(l);
	l->current = CG_OP_NONE;
	l->snap.progress = res.ok ? 100 : 0;
	if (!res.ok) snprintf(l->snap.error, sizeof l->snap.error, "%s", res.text);
	else l->snap.error[0] = 0;
	push_event(l, res.type, res.ok, res.text, res.data, res.data_len, res.cmp, res.rule);
	unlock(l);
}

static void do_disconnect(cg_link *l, int tell)
{
	if (l->lk.port && l->mon_applied) {
		uint8_t off = 0;
		ctr_link_transact(&l->lk, CTR_CMD_MONITOR, &off, 1, NULL, NULL, 150, 1);
	}
	close_port(l);
	lock(l);
	l->snap.state = CG_DISCONNECTED;
	l->snap.error[0] = 0;
	if (tell) push_event(l, CG_EV_DISCONNECTED, 1, "disconnected", NULL, 0, CG_CMP_SAME, -1);
	unlock(l);
}

static void run_send(cg_link *l, const ctr_frame *f)
{
	uint8_t a[15], b[64];
	a[0] = f->bus;
	a[1] = f->flags;
	a[2] = f->dlc;
	for (int i = 0; i < 4; i++) a[3 + i] = (uint8_t)(f->id >> (8 * i));
	memcpy(a + 7, f->data, 8);
	/* never repeated: the frame would go out twice. A missing reply is left to
	 * the status poll to judge. */
	int st = ctr_link_transact(&l->lk, CTR_CMD_SEND, a, 15, NULL, NULL, 500, 1);
	const char *text = st == CTR_ST_OK ? "frame sent" : ctr_link_status_text(st, (char *)b, sizeof b);
	lock(l);
	push_event(l, CG_EV_SEND, st == CTR_ST_OK, text, NULL, 0, CG_CMP_SAME, -1);
	unlock(l);
}

static int worker(void *arg)
{
	cg_link *l = arg;
	for (;;) {
		lock(l);
		if (l->quit) { unlock(l); break; }
		int disconnect = l->want_disconnect;
		if (disconnect) SDL_AtomicSet(&l->abort, 0); /* so that the goodbye is sent */
		/* want_disconnect stays set, refusing other requests, until it is done */
		cg_op op = disconnect ? CG_OP_NONE : l->pending;
		if (op != CG_OP_NONE) {
			l->pending = CG_OP_NONE;
			l->current = op;
		}
		int connected = l->snap.state == CG_CONNECTED;
		int have_send = 0;
		ctr_frame f;
		if (connected && !disconnect && op == CG_OP_NONE && l->send_n) {
			f = l->send_q[l->send_head];
			l->send_head = (l->send_head + 1) % SEND_QUEUE;
			l->send_n--;
			have_send = 1;
		}
		int want = l->mon_want;
		if (!disconnect && op == CG_OP_NONE && !connected) SDL_CondWaitTimeout(l->wake, l->mutex, 100);
		unlock(l);

		if (disconnect) {
			do_disconnect(l, 1);
			lock(l);
			l->want_disconnect = 0;
			if (!l->quit) SDL_AtomicSet(&l->abort, 0); /* asked again meanwhile */
			unlock(l);
		} else if (op != CG_OP_NONE) {
			run_op(l, op);
		} else if (connected) {
			/* monitor first: a frame asked for after switching it on must show */
			if (want != l->mon_applied) apply_monitor(l, want);
			if (have_send && !l->dead) run_send(l, &f);
			if (!l->dead && SDL_GetTicks64() >= l->next_poll) {
				poll_status(l);
				if (!l->dead && !l->misses) read_vars(l);
			}
			if (!l->dead) {
				uint8_t in[CTR_LINK_RXBUF];
				int d = ctr_link_read_packet(&l->lk, in, 10);
				if (d < 0) l->dead = 1;
				else if (d > 0 && in[0] == CTR_PKT_MON) ctr_link_monitor_packet(&l->lk, in, d);
			}
			publish_monitor(l);
			if (l->dead) lose(l);
		}
	}
	SDL_AtomicSet(&l->abort, 0);
	do_disconnect(l, 0);
	return 0;
}

/* ---- requests ---------------------------------------------------------- */

cg_link *cg_link_create(int mon_capacity)
{
	cg_link *l = calloc(1, sizeof *l);
	if (!l) return NULL;
	l->mon_cap = mon_capacity > 0 ? mon_capacity : CG_LINK_MON_DEFAULT;
	l->mon = malloc((size_t)l->mon_cap * sizeof *l->mon);
	l->mutex = SDL_CreateMutex();
	l->wake = SDL_CreateCond();
	if (l->mon && l->mutex && l->wake) l->thread = SDL_CreateThread(worker, "cg_link", l);
	if (!l->thread) {
		if (l->wake) SDL_DestroyCond(l->wake);
		if (l->mutex) SDL_DestroyMutex(l->mutex);
		free(l->mon);
		free(l);
		return NULL;
	}
	return l;
}

void cg_link_destroy(cg_link *l)
{
	if (!l) return;
	lock(l);
	l->quit = 1;
	SDL_AtomicSet(&l->abort, 1);
	SDL_CondSignal(l->wake);
	unlock(l);
	SDL_WaitThread(l->thread, NULL);
	cg_event ev;
	while (cg_link_next_event(l, &ev)) cg_event_free(&ev);
	SDL_DestroyCond(l->wake);
	SDL_DestroyMutex(l->mutex);
	free(l->up_blob);
	free(l->up_text);
	free(l->mon);
	free(l);
}

/* Mutex held. Why a new request cannot be taken now, or NULL. */
static const char *busy(const cg_link *l)
{
	static const char *const why[] = {
		NULL, "busy: connecting", "busy: an upload is running", "busy: a download is running",
		"busy: a compare is running", "busy: erasing", "busy: rebooting"};
	if (l->want_disconnect) return "busy: disconnecting";
	if (l->pending != CG_OP_NONE) return why[l->pending];
	return why[l->current];
}

static const char *need_link(const cg_link *l)
{
	const char *b = busy(l);
	if (b) return b;
	return l->snap.state == CG_CONNECTED ? NULL : "not connected";
}

/* Mutex held. */
static void start_op(cg_link *l, cg_op op)
{
	l->pending = op;
	l->snap.progress = 0;
	SDL_CondSignal(l->wake);
}

const char *cg_link_connect(cg_link *l, const char *path)
{
	if (!path || !*path) return "no port chosen";
	if (strlen(path) >= sizeof l->connect_path) return "the port name is too long";
	lock(l);
	const char *why = busy(l);
	if (!why && l->snap.state == CG_CONNECTED) why = "already connected: disconnect first";
	if (!why) {
		/* nothing of an earlier connection may look current */
		memset(&l->snap, 0, sizeof l->snap);
		l->mon_head = l->mon_n = 0;
		l->mon_want = 0;
		l->send_n = 0;
		snprintf(l->connect_path, sizeof l->connect_path, "%s", path);
		snprintf(l->snap.port, sizeof l->snap.port, "%s", path);
		l->snap.state = CG_CONNECTING;
		start_op(l, CG_OP_CONNECT);
	}
	unlock(l);
	return why;
}

const char *cg_link_disconnect(cg_link *l)
{
	lock(l);
	if (l->pending != CG_OP_NONE) {
		/* not started yet: it still gets its event */
		push_event(l, event_of(l->pending), 0, "cancelled", NULL, 0, CG_CMP_SAME, -1);
		l->pending = CG_OP_NONE;
	}
	l->want_disconnect = 1;
	SDL_AtomicSet(&l->abort, 1);
	SDL_CondSignal(l->wake);
	unlock(l);
	return NULL;
}

static const char *with_image(cg_link *l, cg_op op, const uint8_t *blob, uint32_t blob_len, const char *text,
                              size_t text_len)
{
	if (!blob || blob_len < CTR_HDR_LEN || blob_len > CTR_MAX_BLOB) return "there are no compiled rules";
	if (text_len > 16u * 1024 * 1024) return "the rule text is too large";
	uint8_t *b = malloc(blob_len);
	char *t = malloc(text_len + 1);
	if (!b || !t) { free(b); free(t); return "out of memory"; }
	memcpy(b, blob, blob_len);
	if (text_len) memcpy(t, text, text_len);
	t[text_len] = 0;
	lock(l);
	const char *why = need_link(l);
	if (!why) {
		free(l->up_blob);
		free(l->up_text);
		l->up_blob = b;
		l->up_blob_len = blob_len;
		l->up_text = t;
		l->up_text_len = (uint32_t)text_len;
		start_op(l, op);
	}
	unlock(l);
	if (why) { free(b); free(t); }
	return why;
}

const char *cg_link_upload(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, size_t text_len)
{
	return with_image(l, CG_OP_UPLOAD, blob, blob_len, text, text_len);
}

const char *cg_link_compare(cg_link *l, const uint8_t *blob, uint32_t blob_len, const char *text, size_t text_len)
{
	return with_image(l, CG_OP_COMPARE, blob, blob_len, text, text_len);
}

static const char *simple_op(cg_link *l, cg_op op)
{
	lock(l);
	const char *why = need_link(l);
	if (!why) start_op(l, op);
	unlock(l);
	return why;
}

const char *cg_link_download(cg_link *l) { return simple_op(l, CG_OP_DOWNLOAD); }
const char *cg_link_erase(cg_link *l) { return simple_op(l, CG_OP_ERASE); }
const char *cg_link_reboot(cg_link *l) { return simple_op(l, CG_OP_REBOOT); }

const char *cg_link_monitor(cg_link *l, int on, int sent)
{
	lock(l);
	const char *why = need_link(l);
	if (!why) {
		if (on && !l->mon_want) l->snap.mon_dropped = 0;
		l->mon_want = on ? (sent ? 3 : 1) : 0;
	}
	unlock(l);
	return why;
}

const char *cg_link_send(cg_link *l, const ctr_frame *f)
{
	if (f->bus >= CTR_NBUS || f->dlc > 8 || f->id > ((f->flags & CTR_FF_EXT) ? 0x1FFFFFFFu : 0x7FFu))
		return "not a valid frame";
	lock(l);
	const char *why = need_link(l);
	if (!why && l->send_n == SEND_QUEUE) why = "too many frames are waiting to be sent";
	if (!why) l->send_q[(l->send_head + l->send_n++) % SEND_QUEUE] = *f;
	unlock(l);
	return why;
}

void cg_link_set_vars_polling(cg_link *l, int on)
{
	lock(l);
	l->vars_poll = on != 0;
	if (!on) l->snap.have_vars = 0;
	unlock(l);
}

void cg_link_snapshot(cg_link *l, cg_snapshot *s)
{
	lock(l);
	*s = l->snap;
	uint64_t now = SDL_GetTicks64();
	s->status_age_ms = s->have_status ? (uint32_t)(now - l->status_at) : 0;
	s->vars_age_ms = s->have_vars ? (uint32_t)(now - l->vars_at) : 0;
	s->op = l->pending != CG_OP_NONE ? l->pending : l->current;
	unlock(l);
}
