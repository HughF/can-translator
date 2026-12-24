/* See ctr_link.h. */
#include "ctr_link.h"
#include <stdio.h>
#include <string.h>

static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

void ctr_link_init(ctr_link *l, serial *port)
{
	memset(l, 0, sizeof *l);
	l->port = port;
}

int ctr_link_read_packet(ctr_link *l, uint8_t *out, int timeout_ms)
{
	for (;;) {
		if (l->in_pos == l->in_len) {
			int r = serial_read(l->port, l->in, (int)sizeof l->in, timeout_ms);
			if (r <= 0) return r;
			l->in_pos = 0;
			l->in_len = r;
		}
		uint8_t c = l->in[l->in_pos++];
		if (c != 0) {
			if (l->rxlen < sizeof l->rxbuf) l->rxbuf[l->rxlen++] = c; else l->rxlen = sizeof l->rxbuf + 1;
			continue;
		}
		unsigned n = l->rxlen;
		l->rxlen = 0;
		if (n == 0 || n > sizeof l->rxbuf) continue;
		int d = ctr_cobs_decode(l->rxbuf, n, out);
		if (d < 4 || ctr_crc16(out, (unsigned)d - 2) != (out[d - 2] | out[d - 1] << 8)) continue;
		return d - 2;
	}
}

void ctr_link_monitor_packet(ctr_link *l, const uint8_t *p, int n)
{
	if (!l->on_monitor) return;
	for (int i = 2; i + CTR_MON_REC <= n; i += CTR_MON_REC) l->on_monitor(l->ctx, p + i);
}

int ctr_link_transact(ctr_link *l, int cmd, const uint8_t *arg, unsigned n, uint8_t *reply, int *rn,
                      int timeout_ms, int tries)
{
	uint8_t pkt[CTR_PKT_MAX], enc[CTR_PKT_MAX + 8], in[CTR_LINK_RXBUF];
	pkt[0] = (uint8_t)cmd;
	pkt[1] = ++l->seq;
	if (n) memcpy(pkt + 2, arg, n);
	unsigned c = ctr_crc16(pkt, n + 2);
	pkt[n + 2] = (uint8_t)c;
	pkt[n + 3] = (uint8_t)(c >> 8);
	unsigned en = ctr_cobs_encode(pkt, n + 4, enc + 1);
	enc[0] = 0; /* a leading zero ends any half-received packet in the module */

	for (int attempt = 0; attempt < tries; attempt++) {
		if (l->cancelled && l->cancelled(l->ctx)) return CTR_LINK_CANCELLED;
		if (serial_write(l->port, enc, (int)en + 1) < 0) return CTR_LINK_NOREPLY;
		/* one deadline for the whole attempt: a stream of monitor packets must not
		 * keep a lost reply waiting for ever */
		uint32_t start = serial_ms();
		for (;;) {
			int left = timeout_ms - (int)(serial_ms() - start);
			if (left <= 0) break;
			if (l->cancelled && l->cancelled(l->ctx)) return CTR_LINK_CANCELLED;
			int d = ctr_link_read_packet(l, in, left > 50 ? 50 : left);
			if (d < 0) return CTR_LINK_NOREPLY;
			if (d == 0) continue;
			if (in[0] == CTR_PKT_MON) { ctr_link_monitor_packet(l, in, d); continue; }
			if (in[0] != (cmd | 0x80) || in[1] != l->seq || d < 3) continue;
			int len = d - 3 > CTR_PKT_MAX ? CTR_PKT_MAX : d - 3;
			if (rn) *rn = len;
			if (reply && len > 0) memcpy(reply, in + 3, (size_t)len);
			return in[2];
		}
	}
	return CTR_LINK_NOREPLY;
}

const char *ctr_link_status_text(int st, char *buf, size_t cap)
{
	switch (st) {
	case CTR_LINK_NOREPLY: return "the module did not answer";
	case CTR_LINK_CANCELLED: return "cancelled";
	case CTR_ST_OK: return "ok";
	case CTR_ST_BADCMD: return "the module does not know this command";
	case CTR_ST_BADARG: return "the module refused the request";
	case CTR_ST_FLASH: return "flash write failed";
	case CTR_ST_NOCFG: return "no configuration is running (or the bus is off or listen-only)";
	case CTR_ST_BUSY: return "the transmit queue is full";
	}
	if (st >= CTR_ST_VERIFY) {
		snprintf(buf, cap, "configuration refused: %s", ctr_strerror(st - CTR_ST_VERIFY));
		return buf;
	}
	return "unknown status";
}

int ctr_hello_decode(const uint8_t *p, int n, ctr_hello *h)
{
	memset(h, 0, sizeof *h);
	if (n < 10) return -1;
	h->proto = p[0];
	h->running = p[1];
	h->area = ctr_rd32(p + 2);
	h->max_blob = ctr_rd32(p + 6);
	size_t v = (size_t)n - 10;
	if (v >= sizeof h->version) v = sizeof h->version - 1;
	memcpy(h->version, p + 10, v);
	return 0;
}

/* Layout: put_status() in core/ctr_proto.c. */
int ctr_status_decode(const uint8_t *p, int n, ctr_status *s)
{
	memset(s, 0, sizeof *s);
	if (n < CTR_STATUS_LEN) return -1;
	s->uptime_ms = ctr_rd32(p);
	s->running = p[4];
	s->cfg_err = p[5];
	s->monitor = p[6];
	s->out_state = p[7];
	for (int i = 0; i < CTR_NIN; i++) s->in_mv[i] = (int32_t)ctr_rd32(p + 8 + 4 * i);
	s->n_fwd = ctr_rd32(p + 20);
	s->n_rewritten = ctr_rd32(p + 24);
	s->n_drop = ctr_rd32(p + 28);
	s->n_generated = ctr_rd32(p + 32);
	s->mon_lost = ctr_rd32(p + 36);
	p += 40;
	for (int b = 0; b < CTR_NBUS; b++, p += 32) {
		ctr_bus_status *u = &s->bus[b];
		u->bitrate = ctr_rd32(p);
		u->mode = p[4];
		u->state = p[5];
		u->tec = p[6];
		u->rec = p[7];
		u->rx = ctr_rd32(p + 8);
		u->tx = ctr_rd32(p + 12);
		u->rx_lost = ctr_rd32(p + 16);
		u->tx_lost = ctr_rd32(p + 20);
		u->busoff = ctr_rd32(p + 24);
		u->errors = ctr_rd32(p + 28);
	}
	return 0;
}

void ctr_mon_decode(const uint8_t *rec, uint32_t *ts_ms, int *tx, ctr_frame *f)
{
	*ts_ms = ctr_rd32(rec);
	*tx = (rec[4] & CTR_MI_TX) != 0;
	f->bus = (rec[4] & CTR_MI_BUS) ? 1 : 0;
	f->flags = (uint8_t)(((rec[4] & CTR_MI_EXT) ? CTR_FF_EXT : 0) | ((rec[4] & CTR_MI_RTR) ? CTR_FF_RTR : 0));
	f->dlc = rec[5] > 8 ? 8 : rec[5];
	f->id = ctr_rd32(rec + 6);
	memcpy(f->data, rec + 10, 8);
}

void ctr_image_build(uint8_t *img, const uint8_t *blob, uint32_t blob_len, const char *text,
                     uint32_t text_len)
{
	wr32(img, CTR_STORE_MAGIC);
	wr32(img + 4, blob_len);
	wr32(img + 8, text_len);
	memcpy(img + CTR_STORE_HDR, blob, blob_len);
	if (text_len) memcpy(img + CTR_STORE_HDR + blob_len, text, text_len);
	wr32(img + 12, ctr_crc32(img + CTR_STORE_HDR, blob_len + text_len, 0));
}

int ctr_link_upload(ctr_link *l, const uint8_t *img, uint32_t total, const ctr_upload_times *t,
                    uint8_t *reply, int *rn, int *stage, ctr_progress_fn progress, void *progress_ctx)
{
	uint8_t a[CTR_PKT_MAX];
	int st;
	*stage = CTR_UP_BEGIN;
	wr32(a, total);
	if ((st = ctr_link_transact(l, CTR_CMD_BEGIN, a, 4, NULL, NULL, t->begin_ms, t->begin_tries))) return st;
	*stage = CTR_UP_DATA;
	for (uint32_t at = 0; at < total;) {
		unsigned n = total - at > CTR_LINK_CHUNK ? CTR_LINK_CHUNK : total - at;
		wr32(a, at);
		memcpy(a + 4, img + at, n);
		if ((st = ctr_link_transact(l, CTR_CMD_DATA, a, n + 4, NULL, NULL, t->data_ms, t->data_tries))) return st;
		at += n;
		if (progress) progress(progress_ctx, at, total);
	}
	*stage = CTR_UP_COMMIT;
	return ctr_link_transact(l, CTR_CMD_COMMIT, NULL, 0, reply, rn, t->commit_ms, t->commit_tries);
}

int ctr_link_read(ctr_link *l, uint32_t at, uint8_t *out, unsigned n, int timeout_ms, int tries)
{
	uint8_t a[5], r[CTR_PKT_MAX];
	int rn = 0;
	if (n > CTR_LINK_CHUNK) return CTR_ST_BADARG;
	wr32(a, at);
	a[4] = (uint8_t)n;
	int st = ctr_link_transact(l, CTR_CMD_READ, a, 5, r, &rn, timeout_ms, tries);
	if (st != CTR_ST_OK) return st;
	if (rn != (int)n) return CTR_LINK_NOREPLY;
	memcpy(out, r, n);
	return CTR_ST_OK;
}
