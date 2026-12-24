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
#define _DEFAULT_SOURCE /* st_mtim */
#endif
#include "cg_doc.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef _WIN32
#include <windows.h>
#endif

/* 0 on success. The time is only ever compared for equality. */
static int file_stamp(const char *path, long long *mtime, long long *size)
{
#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return -1;
	*mtime = (long long)(((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32) |
	                     a.ftLastWriteTime.dwLowDateTime);
	*size = (long long)(((unsigned long long)a.nFileSizeHigh << 32) | a.nFileSizeLow);
#else
	struct stat s;
	if (stat(path, &s)) return -1;
#ifdef __APPLE__
	*mtime = (long long)s.st_mtimespec.tv_sec * 1000000000 + s.st_mtimespec.tv_nsec;
#else
	*mtime = (long long)s.st_mtim.tv_sec * 1000000000 + s.st_mtim.tv_nsec;
#endif
	*size = (long long)s.st_size;
#endif
	return 0;
}

static int is_directory(const char *path)
{
	struct stat s;
	return stat(path, &s) == 0 && (s.st_mode & S_IFMT) == S_IFDIR;
}

static void remember(cg_doc *d, const char *buf)
{
	d->saved_len = strlen(buf);
	d->saved_crc = ctr_crc32((const uint8_t *)buf, (uint32_t)d->saved_len, 0);
	d->modified = 0;
}

void cg_doc_new(cg_doc *d, char *buf, size_t cap)
{
	memset(d, 0, sizeof *d);
	snprintf(buf, cap,
	         "# CAN translator rules. See the Help page.\n"
	         "bus a 500000\n"
	         "bus b 500000\n"
	         "\n");
	remember(d, buf);
}

int cg_doc_load(cg_doc *d, const char *path, char *buf, size_t cap, char *err, size_t errsz)
{
	long long mtime = 0, size = 0;
	if (strlen(path) >= sizeof d->path) { snprintf(err, errsz, "the path is too long"); return -1; }
	if (is_directory(path)) { snprintf(err, errsz, "%s is a directory", path); return -1; }
	/* stamp before reading: a change during the read is then seen afterwards */
	file_stamp(path, &mtime, &size);
	FILE *f = fopen(path, "rb");
	if (!f) { snprintf(err, errsz, "cannot open %s: %s", path, strerror(errno)); return -1; }
	/* room for a CR per line and a BOM over the largest text */
	size_t max = 2 * (size_t)CG_DOC_MAX + 8;
	char *raw = malloc(max);
	if (!raw) { fclose(f); snprintf(err, errsz, "out of memory"); return -1; }
	size_t n = fread(raw, 1, max, f);
	int bad = ferror(f);
	fclose(f);
	if (bad) { snprintf(err, errsz, "cannot read %s", path); free(raw); return -1; }
	if (n && memchr(raw, 0, n)) { snprintf(err, errsz, "%s is not a text file", path); free(raw); return -1; }

	int bom = n >= 3 && !memcmp(raw, "\xEF\xBB\xBF", 3), crlf = 0;
	size_t out = 0;
	for (size_t i = bom ? 3 : 0; i < n; i++) {
		if (raw[i] == '\r' && i + 1 < n && raw[i + 1] == '\n') { crlf = 1; continue; }
		raw[out++] = raw[i];
	}
	if (n == max || out >= cap || out >= CG_DOC_MAX) {
		snprintf(err, errsz, "%s is too large (limit %d KB)", path, CG_DOC_MAX / 1024);
		free(raw);
		return -1;
	}
	memcpy(buf, raw, out);
	buf[out] = 0;
	free(raw);
	if (path != d->path) memcpy(d->path, path, strlen(path) + 1);
	d->bom = bom;
	d->crlf = crlf;
	d->disk_mtime = mtime;
	d->disk_size = size;
	remember(d, buf);
	return 0;
}

int cg_doc_save(cg_doc *d, const char *path, const char *buf, char *err, size_t errsz)
{
	if (!path) path = d->path;
	if (!*path) { snprintf(err, errsz, "no file name"); return -1; }
	if (strlen(path) >= sizeof d->path) { snprintf(err, errsz, "the path is too long"); return -1; }
	FILE *f = fopen(path, "wb");
	if (!f) { snprintf(err, errsz, "cannot write %s: %s", path, strerror(errno)); return -1; }
	int ok = 1;
	if (d->bom) ok = fwrite("\xEF\xBB\xBF", 1, 3, f) == 3;
	for (const char *p = buf; ok && *p; p++) {
		if (*p == '\n' && d->crlf) ok = fputc('\r', f) != EOF;
		if (ok) ok = fputc(*p, f) != EOF;
	}
	if (fclose(f)) ok = 0;
	if (!ok) { snprintf(err, errsz, "writing %s failed: %s", path, strerror(errno)); return -1; }
	if (path != d->path) memcpy(d->path, path, strlen(path) + 1);
	d->disk_mtime = d->disk_size = 0;
	file_stamp(d->path, &d->disk_mtime, &d->disk_size);
	remember(d, buf);
	return 0;
}

void cg_doc_edited(cg_doc *d, const char *buf)
{
	size_t n = strlen(buf);
	d->modified = n != d->saved_len || ctr_crc32((const uint8_t *)buf, (uint32_t)n, 0) != d->saved_crc;
}

int cg_doc_disk_changed(const cg_doc *d)
{
	long long mtime, size;
	if (!d->path[0]) return 0;
	if (file_stamp(d->path, &mtime, &size)) return -1;
	return mtime != d->disk_mtime || size != d->disk_size;
}

void cg_doc_disk_ack(cg_doc *d)
{
	if (d->path[0]) file_stamp(d->path, &d->disk_mtime, &d->disk_size);
	d->saved_len = (size_t)-1; /* the text no longer matches the file */
	d->modified = 1;
}

int cg_doc_compile(const char *text, cg_compiled *out)
{
	memset(out, 0, sizeof *out);
	out->blob_limit = CTR_MAX_BLOB;
	out->error_msg = out->error;
	ctr_compiled *cc = malloc(sizeof *cc);
	if (!cc || ctr_compile(text, cc)) {
		snprintf(out->error, sizeof out->error, "%s", cc && cc->err[0] ? cc->err : "out of memory");
		int n = 0;
		if (sscanf(out->error, "line %d: %n", &out->error_line, &n) == 1 && n) out->error_msg = out->error + n;
		free(cc);
		return 0;
	}
	out->ok = 1;
	out->nrules = cc->nrules;
	out->nvars = cc->nvars;
	out->blob_len = cc->len;
	memcpy(out->blob, cc->blob, cc->len);
	out->blob_crc = ctr_rd32(cc->blob + 12);
	for (int b = 0; b < CTR_NBUS; b++) {
		out->bitrate[b] = ctr_bitrate(cc->blob, b);
		out->listen_only[b] = ctr_listen_only(cc->blob, b);
	}
	memcpy(out->var_name, cc->var_name, sizeof out->var_name);
	const uint8_t *r = cc->blob + CTR_HDR_LEN + 4 * cc->nvars;
	for (int i = 0; i < cc->nrules; i++, r += CTR_RULE_LEN) {
		cg_rule *q = &out->rules[i];
		q->timer = r[0] == CTR_RULE_TIMER;
		q->bus = r[1];
		q->ext = (r[2] & CTR_RF_EXT) != 0;
		q->id = ctr_rd32(r + 4);
		q->mask = ctr_rd32(r + 8);
		q->period_ms = ctr_rd32(r + 12);
		q->line = cc->rule_line[i];
		memcpy(q->name, cc->rule_name[i], sizeof q->name);
	}
	free(cc);
	return 1;
}

int cg_doc_match_rule(const cg_compiled *c, int bus, uint32_t id, int ext)
{
	if (!c->ok) return -1;
	for (int i = 0; i < c->nrules; i++) {
		const cg_rule *r = &c->rules[i];
		if (r->timer || r->bus != bus || r->ext != (ext != 0)) continue;
		if ((id & r->mask) == (r->id & r->mask)) return i;
	}
	return -1;
}

static const struct { const char *title, *text; } SNIPPETS[CG_SNIP_COUNT] = {
	{"Bridge everything",
	 "# every message no rule matches is passed to the other bus\n"
	 "pass a>b\n"
	 "pass b>a\n"},
	{"Drop an ID",
	 "# do not forward this message\n"
	 "on a 0x100\n"
	 "    drop\n"},
	{"Change a byte",
	 "# forward with one byte replaced\n"
	 "on a 0x100\n"
	 "    d[1] = 0x05\n"},
	{"Move a message to another ID",
	 "# same data, different ID\n"
	 "on a 0x100\n"
	 "    id = 0x200\n"},
	{"Rescale a signal",
	 "# 16-bit signal from bit 16, low byte first: multiply by 39/10\n"
	 "on a 0x100\n"
	 "    le(16, 16) = le(16, 16) * 39 / 10\n"},
	{"Counter and checksum",
	 "# 4-bit counter in byte 6, XOR of bytes 0 to 6 in byte 7\n"
	 "var counter\n"
	 "on a 0x100\n"
	 "    counter = (counter + 1) & 15\n"
	 "    le(48, 4) = counter\n"
	 "    d[7] = xorsum(0, 6)\n"},
	{"Send a message on a timer",
	 "# build a message of your own every 100 ms\n"
	 "every 100 ms send b 0x300 dlc 8\n"
	 "    d[0] = 0x01\n"},
	{"Drive an output from a signal",
	 "# output 1 on while the signal is above the limit\n"
	 "on a 0x100\n"
	 "    out1 = be(7, 16) > 1000\n"},
};

const char *cg_doc_snippet_title(int n) { return n >= 0 && n < CG_SNIP_COUNT ? SNIPPETS[n].title : ""; }
const char *cg_doc_snippet(int n) { return n >= 0 && n < CG_SNIP_COUNT ? SNIPPETS[n].text : ""; }

char *cg_doc_rule_skeleton(int bus, uint32_t id, int ext, char *out, size_t cap)
{
	snprintf(out, cap, ext ? "on %c 0x%08X ext\n    # changes go here\n" : "on %c 0x%03X\n    # changes go here\n",
	         bus ? 'b' : 'a', id);
	return out;
}

long cg_doc_insert(char *buf, size_t cap, size_t at, const char *text)
{
	size_t len = strlen(buf), n = strlen(text);
	if (at > len) at = len;
	if (at < len)
		while (at > 0 && buf[at - 1] != '\n') at--;
	size_t pre = at > 0 && buf[at - 1] != '\n'; /* appending after an unfinished line */
	if (len + pre + n + 1 > cap) return -1;
	memmove(buf + at + pre + n, buf + at, len - at + 1);
	if (pre) buf[at] = '\n';
	memcpy(buf + at + pre, text, n);
	return (long)(at + pre + n);
}

size_t cg_doc_line_offset(const char *buf, int line, size_t *chars)
{
	size_t i = 0, c = 0;
	for (int n = 1; n < line && buf[i]; i++) {
		if (((unsigned char)buf[i] & 0xC0) != 0x80) c++;
		if (buf[i] == '\n') n++;
	}
	if (chars) *chars = c;
	return i;
}
