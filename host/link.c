/* cantr commands that talk to a module over its USB serial port. */
#include "cantr.h"
#include "ctr_link.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ctr_link lk;
static volatile sig_atomic_t stop_flag;

static void on_sigint(int s) { (void)s; stop_flag = 1; }

static int transact(int cmd, const uint8_t *arg, unsigned n, uint8_t *reply, int *rn, int timeout_ms)
{
	return ctr_link_transact(&lk, cmd, arg, n, reply, rn, timeout_ms, 3);
}

static const char *status_text(int st)
{
	static char buf[64];
	return ctr_link_status_text(st, buf, sizeof buf);
}

static int fail(int st)
{
	fprintf(stderr, "cantr: %s\n", status_text(st));
	return 1;
}

static int open_port(const char *path)
{
	if (!path) path = getenv("CANTR_PORT");
	if (!path) path = serial_find();
	if (!path) {
		fprintf(stderr, "cantr: no CAN translator found. Give the port with -p or set CANTR_PORT.\n");
		return -1;
	}
	serial *port = serial_open(path);
	if (port) ctr_link_init(&lk, port);
	if (!port) { fprintf(stderr, "cantr: cannot open %s\n", path); return -1; }
	uint8_t r[CTR_PKT_MAX];
	int rn = 0, st = transact(CTR_CMD_HELLO, NULL, 0, r, &rn, 500);
	if (st != CTR_ST_OK || rn < 10) { fprintf(stderr, "cantr: nothing on %s answers as a CAN translator\n", path); return -1; }
	if (r[0] != CTR_PROTO_VERSION) {
		fprintf(stderr, "cantr: the module speaks protocol %d, this tool speaks %d\n", r[0], CTR_PROTO_VERSION);
		return -1;
	}
	return 0;
}

static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* ---- upload / download ------------------------------------------------- */

static int do_upload(const char *file)
{
	char *src;
	long src_len;
	ctr_compiled *cc = compile_file(file, &src, &src_len);
	if (!cc) return 1;

	uint8_t r[CTR_PKT_MAX];
	int rn, st = transact(CTR_CMD_HELLO, NULL, 0, r, &rn, 500);
	if (st) return fail(st);
	uint32_t area = ctr_rd32(r + 2);
	uint32_t total = CTR_STORE_HDR + cc->len + (uint32_t)src_len;
	if (total > area) {
		/* the rules matter more than the text: store them without it */
		fprintf(stderr, "cantr: rule text does not fit in the module (%u of %u bytes); storing the rules only\n", total, area);
		src_len = 0;
		total = CTR_STORE_HDR + cc->len;
	}
	uint8_t *img = malloc(total);
	ctr_image_build(img, cc->blob, cc->len, src, (uint32_t)src_len);

	const ctr_upload_times times = {8000, 3, 2000, 3, 3000, 3};
	int stage;
	rn = 0;
	st = ctr_link_upload(&lk, img, total, &times, r, &rn, &stage, NULL, NULL);
	if (st && stage != CTR_UP_COMMIT) return fail(st);
	if (st) {
		fail(st);
		if (st >= CTR_ST_VERIFY && rn >= 4) {
			int where = (int16_t)ctr_rd16(r);
			if (where >= 0 && where < cc->nrules)
				fprintf(stderr, "cantr: in the rule at line %d of %s\n", cc->rule_line[where], file);
		}
		fprintf(stderr, "cantr: the module is NOT translating\n");
		return 1;
	}
	printf("%s: stored (%u bytes) and running\n", file, total);
	return 0;
}

static int do_download(const char *out)
{
	uint8_t a[8], r[CTR_PKT_MAX];
	int rn, st;
	wr32(a, 0);
	a[4] = CTR_STORE_HDR;
	if ((st = transact(CTR_CMD_READ, a, 5, r, &rn, 1000))) return fail(st);
	if (rn != CTR_STORE_HDR || ctr_rd32(r) != CTR_STORE_MAGIC) {
		fprintf(stderr, "cantr: the module holds no configuration\n");
		return 1;
	}
	uint32_t bl = ctr_rd32(r + 4), tl = ctr_rd32(r + 8);
	if (!tl) { fprintf(stderr, "cantr: the module holds rules but not their text\n"); return 1; }
	FILE *f = out ? fopen(out, "wb") : stdout;
	if (!f) { fprintf(stderr, "cantr: cannot write %s\n", out); return 1; }
	for (uint32_t at = 0; at < tl;) {
		unsigned n = tl - at > 192 ? 192 : tl - at;
		wr32(a, CTR_STORE_HDR + bl + at);
		a[4] = (uint8_t)n;
		if ((st = transact(CTR_CMD_READ, a, 5, r, &rn, 1000)) || rn != (int)n) return fail(st ? st : -1);
		fwrite(r, 1, n, f);
		at += n;
	}
	if (out) { fclose(f); printf("%s: %u bytes\n", out, tl); }
	return 0;
}

/* ---- status ------------------------------------------------------------ */

static int do_status(void)
{
	static const char *const mode[] = {"off", "listen only", "normal"};
	static const char *const state[] = {"ok", "error warning", "error passive", "BUS OFF"};
	uint8_t r[CTR_PKT_MAX], h[CTR_PKT_MAX];
	int rn, hn, st;
	if ((st = transact(CTR_CMD_HELLO, NULL, 0, h, &hn, 500))) return fail(st);
	if ((st = transact(CTR_CMD_STATUS, NULL, 0, r, &rn, 1000))) return fail(st);
	ctr_status s;
	ctr_hello hi;
	if (ctr_status_decode(r, rn, &s) || ctr_hello_decode(h, hn, &hi)) return fail(-1);
	uint32_t up = s.uptime_ms;
	printf("firmware %s, up %u.%03u s\n", hi.version, up / 1000, up % 1000);
	if (s.running) printf("translating\n");
	else if (s.cfg_err) printf("NOT translating: stored %s\n", status_text(s.cfg_err));
	else printf("NOT translating: no configuration stored\n");
	printf("monitor %s, out1 %s, out2 %s\n", s.monitor ? "on" : "off", (s.out_state & 1) ? "on" : "off",
	       (s.out_state & 2) ? "on" : "off");
	printf("in1 %.2f V, in2 %.2f V, supply %.2f V\n", s.in_mv[0] / 1000.0, s.in_mv[1] / 1000.0, s.in_mv[2] / 1000.0);
	printf("frames: %u passed unchanged, %u through a rule, %u dropped by rules, %u generated\n",
	       s.n_fwd, s.n_rewritten, s.n_drop, s.n_generated);
	if (s.mon_lost) printf("monitor records lost (PC too slow): %u\n", s.mon_lost);
	for (int b = 0; b < CTR_NBUS; b++) {
		const ctr_bus_status *u = &s.bus[b];
		printf("bus %c: ", 'a' + b);
		if (u->mode == CTR_CAN_OFF) { printf("off\n"); continue; }
		printf("%u bit/s, %s, %s (tx errors %u, rx errors %u)\n", u->bitrate, mode[u->mode & 3], state[u->state & 3],
		       u->tec, u->rec);
		printf("       received %u, sent %u, bus-off events %u, bus errors %u\n", u->rx, u->tx, u->busoff, u->errors);
		if (u->rx_lost || u->tx_lost)
			printf("       LOST: %u received frames (queue full), %u frames not sent (queue full)\n", u->rx_lost, u->tx_lost);
	}
	return 0;
}

/* ---- monitor ----------------------------------------------------------- */

typedef struct {
	uint32_t id;
	uint8_t bus, ext, dlc, last[8], changed[8];
	uint32_t count, first_ts, last_ts;
} idrow;

static idrow *rows;
static int nrows, rows_cap, mon_ids, mon_tx;
static unsigned long mon_count;

static void mon_record(void *ctx, const uint8_t *rec)
{
	uint32_t ts;
	ctr_frame f;
	int tx;
	(void)ctx;
	ctr_mon_decode(rec, &ts, &tx, &f);
	mon_count++;

	if (!mon_ids) {
		char txt[40];
		format_frame_text(&f, txt);
		printf("(%u.%03u000) can%d %s%s\n", ts / 1000, ts % 1000, f.bus, txt, tx ? " T" : "");
		return;
	}
	if (tx) return;
	idrow *r = NULL;
	for (int i = 0; i < nrows; i++)
		if (rows[i].id == f.id && rows[i].bus == f.bus && rows[i].ext == (f.flags & CTR_FF_EXT)) { r = &rows[i]; break; }
	if (!r) {
		if (nrows == rows_cap) rows = realloc(rows, (size_t)(rows_cap = rows_cap ? rows_cap * 2 : 64) * sizeof *rows);
		r = &rows[nrows++];
		memset(r, 0, sizeof *r);
		r->id = f.id; r->bus = f.bus; r->ext = f.flags & CTR_FF_EXT;
		r->first_ts = ts;
		memcpy(r->last, f.data, 8);
	}
	for (int i = 0; i < 8; i++) if (r->last[i] != f.data[i]) r->changed[i] = 1;
	memcpy(r->last, f.data, 8);
	r->dlc = f.dlc;
	r->last_ts = ts;
	r->count++;
}

static int row_cmp(const void *a, const void *b)
{
	const idrow *x = a, *y = b;
	if (x->bus != y->bus) return x->bus - y->bus;
	return x->id < y->id ? -1 : x->id > y->id;
}

static void print_ids(void)
{
	qsort(rows, (size_t)nrows, sizeof *rows, row_cmp);
	printf("bus  id        count  period   dlc  data (last)       changing\n");
	for (int i = 0; i < nrows; i++) {
		idrow *r = &rows[i];
		char id[12], per[16] = "-", data[20] = "", chg[9];
		snprintf(id, sizeof id, r->ext ? "%08X" : "%03X", r->id);
		if (r->count > 1) snprintf(per, sizeof per, "%.1f ms", (double)(r->last_ts - r->first_ts) / (r->count - 1));
		for (int k = 0; k < r->dlc; k++) sprintf(data + 2 * k, "%02X", r->last[k]);
		for (int k = 0; k < 8; k++) chg[k] = k >= r->dlc ? ' ' : r->changed[k] ? 'X' : '.';
		chg[8] = 0;
		printf(" %c   %-8s %6u  %-8s  %d   %-16s  %s\n", 'a' + r->bus, id, r->count, per, r->dlc, data, chg);
	}
	if (!nrows) printf("(no frames seen)\n");
}

static int do_monitor(int ids, int tx, double seconds)
{
	uint8_t a[1] = {(uint8_t)(tx ? 3 : 1)}, in[CTR_LINK_RXBUF];
	int st;
	mon_ids = ids;
	mon_tx = tx;
	lk.on_monitor = mon_record;
	signal(SIGINT, on_sigint);
	if ((st = transact(CTR_CMD_MONITOR, a, 1, NULL, NULL, 1000))) return fail(st);
	if (ids) fprintf(stderr, "collecting%s\n", seconds > 0 ? "" : ", press Ctrl-C for the table");
	int left = seconds > 0 ? (int)(seconds * 10) : -1, gone = 0;
	while (!stop_flag && left != 0) {
		int d = ctr_link_read_packet(&lk, in, 100);
		if (d < 0) { gone = 1; break; }
		if (d == 0) { if (left > 0) left--; fflush(stdout); continue; }
		if (in[0] == CTR_PKT_MON) ctr_link_monitor_packet(&lk, in, d);
	}
	lk.on_monitor = NULL;
	if (gone) { fprintf(stderr, "cantr: the module has gone\n"); return 1; }
	a[0] = 0;
	transact(CTR_CMD_MONITOR, a, 1, NULL, NULL, 1000);
	if (ids) print_ids();
	fflush(stdout);
	fprintf(stderr, "%lu frames\n", mon_count);
	return 0;
}

/* ---- small commands ---------------------------------------------------- */

static int do_vars(const char *file)
{
	ctr_compiled *cc = compile_file(file, NULL, NULL);
	if (!cc) return 1;
	/* make sure the module runs this very file, or the names would be wrong */
	uint8_t a[8], r[CTR_PKT_MAX];
	int rn, st;
	wr32(a, 0);
	a[4] = CTR_STORE_HDR + 16;
	if ((st = transact(CTR_CMD_READ, a, 5, r, &rn, 1000))) return fail(st);
	if (ctr_rd32(r) != CTR_STORE_MAGIC || memcmp(r + CTR_STORE_HDR, cc->blob, 16)) {
		fprintf(stderr, "cantr: the module is not running %s (upload it first)\n", file);
		return 1;
	}
	for (int i = 0; i < cc->nvars; i += 48) {
		a[0] = (uint8_t)i;
		a[1] = (uint8_t)(cc->nvars - i > 48 ? 48 : cc->nvars - i);
		if ((st = transact(CTR_CMD_VARS, a, 2, r, &rn, 1000))) return fail(st);
		for (int k = 0; k < a[1]; k++) {
			int32_t v = (int32_t)ctr_rd32(r + 4 * k);
			printf("%-24s %11d  0x%08X\n", cc->var_name[i + k], v, (uint32_t)v);
		}
	}
	if (!cc->nvars) printf("(%s declares no variables)\n", file);
	return 0;
}

static int do_send(const char *busname, const char *text)
{
	ctr_frame f;
	uint8_t a[15];
	if ((busname[0] != 'a' && busname[0] != 'b') || busname[1] || parse_frame_text(text, &f)) return -1;
	a[0] = (uint8_t)(busname[0] - 'a');
	a[1] = f.flags;
	a[2] = f.dlc;
	wr32(a + 3, f.id);
	memcpy(a + 7, f.data, 8);
	int st = transact(CTR_CMD_SEND, a, 15, NULL, NULL, 1000);
	return st ? fail(st) : 0;
}

int cmd_link(const char *cmd, int argc, char **argv)
{
	const char *p = NULL, *out = NULL, *pos[2] = {NULL, NULL};
	int npos = 0, ids = 0, tx = 0;
	double seconds = 0;
	for (int i = 0; i < argc; i++) {
		if (!strcmp(argv[i], "-p") && i + 1 < argc) p = argv[++i];
		else if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
		else if (!strcmp(argv[i], "-t") && i + 1 < argc) seconds = atof(argv[++i]);
		else if (!strcmp(argv[i], "--ids")) ids = 1;
		else if (!strcmp(argv[i], "--tx")) tx = 1;
		else if (argv[i][0] != '-' && npos < 2) pos[npos++] = argv[i];
		else return -1;
	}
	int need = !strcmp(cmd, "upload") || !strcmp(cmd, "vars") ? 1 : !strcmp(cmd, "send") ? 2 :
	           (!strcmp(cmd, "download") || !strcmp(cmd, "status") || !strcmp(cmd, "monitor") || !strcmp(cmd, "erase")) ? 0 : -1;
	if (need < 0 || npos != need) return -1;
	if (open_port(p)) return 1;

	int r;
	if (!strcmp(cmd, "upload")) r = do_upload(pos[0]);
	else if (!strcmp(cmd, "download")) r = do_download(out);
	else if (!strcmp(cmd, "status")) r = do_status();
	else if (!strcmp(cmd, "monitor")) r = do_monitor(ids, tx, seconds);
	else if (!strcmp(cmd, "vars")) r = do_vars(pos[0]);
	else if (!strcmp(cmd, "send")) r = do_send(pos[0], pos[1]);
	else {
		int st = transact(CTR_CMD_ERASE, NULL, 0, NULL, NULL, 8000);
		r = st ? fail(st) : 0;
		if (!st) printf("configuration erased; the module is silent on both buses\n");
	}
	serial_close(lk.port);
	return r;
}
