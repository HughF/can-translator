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
 * cg_doc.h - the rule text: files, compiling, snippets.
 *
 * The text itself lives in the caller's edit buffer (NUL terminated, at most
 * CG_DOC_MAX - 1 bytes); cg_doc only remembers which file it belongs to. No
 * SDL, no threads of its own: call from one thread (the UI).
 * Paths are passed to fopen() unchanged.
 */
#ifndef CG_DOC_H
#define CG_DOC_H

#include "ctr_compile.h"
#include <stddef.h>
#include <stdint.h>

#define CG_DOC_MAX      (256 * 1024)
#define CG_DOC_PATH_MAX 512
#define CG_ERR_MAX      256

typedef struct {
	char path[CG_DOC_PATH_MAX]; /* "" for a new, never saved text */
	int modified;               /* differs from what was last loaded or saved */
	/* private */
	uint32_t saved_crc;
	size_t saved_len;
	int crlf, bom; /* how the file was written, so that saving keeps it */
	long long disk_mtime, disk_size;
} cg_doc;

/* A new file: fills buf with a small starting text. Never fails (cap >= 512). */
void cg_doc_new(cg_doc *d, char *buf, size_t cap);

/* Loads a file into buf. CR LF line ends become LF. 0 on success; on failure -1,
 * a message in err, and d and buf are left as they were. */
int cg_doc_load(cg_doc *d, const char *path, char *buf, size_t cap, char *err, size_t errsz);

/* Writes buf to path, or to d->path when path is NULL. 0 on success, else -1 and
 * a message in err. */
int cg_doc_save(cg_doc *d, const char *path, const char *buf, char *err, size_t errsz);

/* Call after every change of the buffer: updates d->modified. */
void cg_doc_edited(cg_doc *d, const char *buf);

/* Has the file on disk changed since it was loaded or saved? 1 yes (size or
 * modification time differ), 0 no or no file, -1 it has gone. To reload:
 * cg_doc_load(d, d->path, ...). */
int cg_doc_disk_changed(const cg_doc *d);

/* Accept the file on disk as seen, so that cg_doc_disk_changed() stops saying 1
 * (the user kept the editor text). Marks the text modified. */
void cg_doc_disk_ack(cg_doc *d);

/* ---- compiling ----------------------------------------------------- */

typedef struct {
	uint8_t timer;     /* 0 "on" rule, 1 "every" rule */
	uint8_t bus;       /* bus received on; for a timer the bus sent to */
	uint8_t ext;
	uint32_t id, mask;
	uint32_t period_ms; /* timers only */
	int line;           /* 1-based line of the "on" / "every" */
	char name[32];      /* "" when not named */
} cg_rule;

typedef struct {
	int ok;
	char error[CG_ERR_MAX]; /* "line N: message" when !ok */
	int error_line;         /* N, or 0 when unknown; may be one past the last line */
	const char *error_msg;  /* points into error, after "line N: " */

	/* the rest is valid when ok */
	int nrules, nvars;
	uint32_t blob_len, blob_limit, blob_crc; /* blob_crc: compare with cg_snapshot.cfg_crc */
	uint32_t bitrate[2];    /* 0: bus not used */
	int listen_only[2];
	cg_rule rules[CTR_MAX_RULES];
	char var_name[CTR_MAX_VARS][32];
	uint8_t blob[CTR_MAX_BLOB];
} cg_compiled;

/* Compiles text into *out (about 30 KB: keep it static or on the heap).
 * Returns out->ok. */
int cg_doc_compile(const char *text, cg_compiled *out);

/* Index of the "on" rule that runs for a frame received on bus, or -1 (also
 * when !c->ok). Same test as the interpreter: first match wins. */
int cg_doc_match_rule(const cg_compiled *c, int bus, uint32_t id, int ext);

/* ---- snippets and editing helpers ---------------------------------- */

enum {
	CG_SNIP_BRIDGE, CG_SNIP_DROP_ID, CG_SNIP_CHANGE_BYTE, CG_SNIP_MOVE_ID,
	CG_SNIP_RESCALE, CG_SNIP_COUNTER_CRC, CG_SNIP_TIMER, CG_SNIP_OUTPUT,
	CG_SNIP_COUNT
};

const char *cg_doc_snippet_title(int n);
const char *cg_doc_snippet(int n); /* ends with a newline; static storage */

/* The start of a rule for one message, ending with a newline. Returns out. */
char *cg_doc_rule_skeleton(int bus, uint32_t id, int ext, char *out, size_t cap);

/* Inserts text as whole lines before the line containing byte offset at (at the
 * end when at >= strlen(buf)). Returns the byte offset just after the inserted
 * text, or -1 when it does not fit (buf unchanged). Call cg_doc_edited after. */
long cg_doc_insert(char *buf, size_t cap, size_t at, const char *text);

/* Byte offset of the start of a 1-based line (end of text when past it). When
 * chars is not NULL it gets the offset counted in UTF-8 characters. */
size_t cg_doc_line_offset(const char *buf, int line, size_t *chars);

#endif
