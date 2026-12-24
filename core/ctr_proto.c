#include "ctr_proto.h"
#include <string.h>

uint16_t ctr_crc16(const uint8_t *p, unsigned len)
{
	uint16_t c = 0xFFFF;
	while (len--) {
		c ^= (uint16_t)(*p++ << 8);
		for (int i = 0; i < 8; i++) c = (uint16_t)((c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1);
	}
	return c;
}

unsigned ctr_cobs_encode(const uint8_t *in, unsigned len, uint8_t *out)
{
	unsigned o = 1, code_at = 0;
	uint8_t code = 1;
	for (unsigned i = 0; i < len; i++) {
		if (in[i] == 0) {
			out[code_at] = code;
			code_at = o++;
			code = 1;
		} else {
			out[o++] = in[i];
			if (++code == 0xFF) {
				out[code_at] = code;
				code_at = o++;
				code = 1;
			}
		}
	}
	out[code_at] = code;
	out[o++] = 0;
	return o;
}

int ctr_cobs_decode(const uint8_t *in, unsigned len, uint8_t *out)
{
	unsigned i = 0, o = 0;
	while (i < len) {
		uint8_t code = in[i++];
		if (code == 0 || i + code - 1 > len) return -1;
		for (unsigned k = 1; k < code; k++) out[o++] = in[i++];
		if (code != 0xFF && i < len) out[o++] = 0;
	}
	return (int)o;
}

int ctr_can_timing(uint32_t clk, uint32_t bitrate, uint32_t *btr)
{
	int best = -1;
	if (!bitrate) return -1;
	for (uint32_t n = 20; n >= 8; n--) { /* time quanta per bit; more is finer */
		uint32_t brp = (clk + bitrate * n / 2) / (bitrate * n);
		if (brp < 1 || brp > 1024) continue;
		uint32_t actual = clk / (brp * n);
		uint32_t diff = actual > bitrate ? actual - bitrate : bitrate - actual;
		int err = (int)((uint64_t)diff * 10000 / bitrate);
		if (best >= 0 && err >= best) continue;
		uint32_t ts1 = (n * 8 + 5) / 10 - 1, ts2 = n - 1 - ts1;
		if (ts1 < 1 || ts1 > 16 || ts2 < 1 || ts2 > 8) continue;
		uint32_t sjw = ts2 < 4 ? ts2 : 4;
		best = err;
		*btr = (brp - 1) | (ts1 - 1) << 16 | (ts2 - 1) << 20 | (sjw - 1) << 24;
		if (err == 0 && n <= 16) break;
	}
	return best;
}

static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

int ctr_store_check(const uint8_t *img, uint32_t area, const uint8_t **blob, uint32_t *blob_len,
                    uint32_t *text_len, int *where, int *off)
{
	int w_, o_;
	if (!where) where = &w_;
	if (!off) off = &o_;
	*where = -1;
	*off = 0;
	if (ctr_rd32(img) != CTR_STORE_MAGIC) return CTR_ST_NOCFG;
	uint32_t bl = ctr_rd32(img + 4), tl = ctr_rd32(img + 8);
	if (bl > CTR_MAX_BLOB || tl > area || CTR_STORE_HDR + bl + tl > area) return CTR_ST_VERIFY + CTR_E_SIZE;
	if (ctr_crc32(img + CTR_STORE_HDR, bl + tl, 0) != ctr_rd32(img + 12)) return CTR_ST_VERIFY + CTR_E_CRC;
	int e = ctr_verify(img + CTR_STORE_HDR, bl, where, off);
	if (e) return CTR_ST_VERIFY + e;
	if (blob) *blob = img + CTR_STORE_HDR;
	if (blob_len) *blob_len = bl;
	if (text_len) *text_len = tl;
	return CTR_ST_OK;
}

/* ---- monitor ----------------------------------------------------------- */

static void mon_add(ctr_app *a, const ctr_frame *f, int tx)
{
	unsigned next = (a->mon_head + 1u) % CTR_MON_RING;
	if (next == a->mon_tail) { a->mon_lost++; return; }
	uint8_t *r = a->mon[a->mon_head];
	wr32(r, a->now);
	r[4] = (uint8_t)((f->bus ? CTR_MI_BUS : 0) | (tx ? CTR_MI_TX : 0) |
	                 ((f->flags & CTR_FF_EXT) ? CTR_MI_EXT : 0) | ((f->flags & CTR_FF_RTR) ? CTR_MI_RTR : 0));
	r[5] = f->dlc;
	wr32(r + 6, f->id);
	memcpy(r + 10, f->data, 8);
	a->mon_head = (uint16_t)next;
}

static int send_packet(ctr_app *a, uint8_t *pkt, unsigned len)
{
	uint8_t enc[CTR_PKT_MAX + 8];
	wr16(pkt + len, ctr_crc16(pkt, len));
	unsigned n = ctr_cobs_encode(pkt, len + 2, enc);
	return a->hal.usb_write(a->hal.ctx, enc, (int)n);
}

static void mon_flush(ctr_app *a)
{
	while (a->mon_tail != a->mon_head) {
		uint8_t pkt[CTR_PKT_MAX];
		unsigned n = 2, t = a->mon_tail;
		pkt[0] = CTR_PKT_MON;
		pkt[1] = 0;
		while (t != a->mon_head && n + CTR_MON_REC <= CTR_PKT_MAX - 2 - 16) {
			memcpy(pkt + n, a->mon[t], CTR_MON_REC);
			n += CTR_MON_REC;
			t = (t + 1u) % CTR_MON_RING;
		}
		if (!send_packet(a, pkt, n)) return; /* the PC is not keeping up: try again later */
		a->mon_tail = (uint16_t)t;
	}
}

/* ---- translation ------------------------------------------------------- */

static int bus_mode(ctr_app *a, int bus)
{
	if (!a->running) return CTR_CAN_OFF;
	if (!ctr_bitrate(a->eng.blob, bus)) return CTR_CAN_OFF;
	return ctr_listen_only(a->eng.blob, bus) ? CTR_CAN_LISTEN : CTR_CAN_NORMAL;
}

static void app_tx(void *ctx, const ctr_frame *f)
{
	ctr_app *a = ctx;
	if (bus_mode(a, f->bus) != CTR_CAN_NORMAL) return;
	if (a->hal.can_tx(a->hal.ctx, f) == 0 && (a->monitor & 2)) mon_add(a, f, 1);
}

static void app_out(void *ctx, int n, int on)
{
	ctr_app *a = ctx;
	if (on) a->out_state |= (uint8_t)(1u << n); else a->out_state &= (uint8_t)~(1u << n);
	a->hal.set_out(a->hal.ctx, n, on);
}

static int32_t app_in(void *ctx, int n)
{
	ctr_app *a = ctx;
	return a->hal.get_in(a->hal.ctx, n);
}

static void stop(ctr_app *a)
{
	a->running = 0;
	for (int b = 0; b < CTR_NBUS; b++) a->hal.can_config(a->hal.ctx, b, 0, CTR_CAN_OFF);
	for (int n = 0; n < CTR_NOUT; n++) app_out(a, n, 0);
}

/* Checks the stored image and starts translating if it is good. */
static int start(ctr_app *a, int *where, int *off)
{
	const uint8_t *blob = NULL; /* quiets gcc -O2; set whenever the check passes */
	stop(a);
	int st = ctr_store_check(a->hal.store, a->hal.store_size, &blob, NULL, NULL, where, off);
	a->cfg_err = (uint8_t)(st == CTR_ST_NOCFG ? 0 : st);
	if (st != CTR_ST_OK) return st;
	ctr_hal h = {app_tx, app_out, app_in, a};
	ctr_init(&a->eng, blob, &h, a->now);
	a->running = 1;
	for (int b = 0; b < CTR_NBUS; b++)
		a->hal.can_config(a->hal.ctx, b, ctr_bitrate(blob, b), bus_mode(a, b));
	return CTR_ST_OK;
}

void ctr_app_init(ctr_app *a, const ctr_app_hal *hal, uint32_t now)
{
	memset(a, 0, sizeof *a);
	a->hal = *hal;
	a->now = now;
	start(a, NULL, NULL);
}

void ctr_app_can_rx(ctr_app *a, const ctr_frame *f, uint32_t now)
{
	a->now = now;
	if (a->monitor & 1) mon_add(a, f, 0);
	if (a->running) ctr_rx(&a->eng, f, now);
}

void ctr_app_poll(ctr_app *a, uint32_t now)
{
	a->now = now;
	if (a->running) ctr_tick(&a->eng, now);
	if (a->monitor) mon_flush(a);
}

/* ---- commands ---------------------------------------------------------- */

static unsigned put_status(ctr_app *a, uint8_t *p)
{
	uint8_t *s = p;
	wr32(p, a->now); p += 4;
	*p++ = a->running; *p++ = a->cfg_err; *p++ = a->monitor; *p++ = a->out_state;
	for (int i = 0; i < CTR_NIN; i++, p += 4) wr32(p, (uint32_t)a->hal.get_in(a->hal.ctx, i));
	wr32(p, a->running ? a->eng.n_fwd : 0); p += 4;
	wr32(p, a->running ? a->eng.n_rewritten : 0); p += 4;
	wr32(p, a->running ? a->eng.n_drop : 0); p += 4;
	wr32(p, a->running ? a->eng.n_generated : 0); p += 4;
	wr32(p, a->mon_lost); p += 4;
	for (int b = 0; b < CTR_NBUS; b++) {
		ctr_can_stats st;
		memset(&st, 0, sizeof st);
		a->hal.can_stats(a->hal.ctx, b, &st);
		wr32(p, a->running ? ctr_bitrate(a->eng.blob, b) : 0); p += 4;
		*p++ = (uint8_t)bus_mode(a, b); *p++ = st.state; *p++ = st.tec; *p++ = st.rec;
		wr32(p, st.rx); p += 4; wr32(p, st.tx); p += 4;
		wr32(p, st.rx_lost); p += 4; wr32(p, st.tx_lost); p += 4;
		wr32(p, st.busoff); p += 4; wr32(p, st.errors); p += 4;
	}
	return (unsigned)(p - s);
}

static int flush_page(ctr_app *a, uint32_t end)
{
	uint32_t base = (end - 1) / CTR_PAGE * CTR_PAGE;
	int r = a->hal.store_write(a->hal.ctx, base, a->page);
	memset(a->page, 0xFF, CTR_PAGE);
	return r;
}

static void command(ctr_app *a, const uint8_t *q, unsigned len)
{
	uint8_t r[CTR_PKT_MAX];
	const uint8_t *arg = q + 2;
	unsigned n = len - 2, rn = 3;
	uint8_t st = CTR_ST_OK;
	int reboot = 0;
	r[0] = q[0] | 0x80;
	r[1] = q[1];

	switch (q[0]) {
	case CTR_CMD_HELLO:
		r[rn++] = CTR_PROTO_VERSION;
		r[rn++] = a->running;
		wr32(r + rn, a->hal.store_size); rn += 4;
		wr32(r + rn, CTR_MAX_BLOB); rn += 4;
		memcpy(r + rn, CTR_FW_VERSION, sizeof CTR_FW_VERSION - 1); rn += sizeof CTR_FW_VERSION - 1;
		break;
	case CTR_CMD_STATUS:
		rn += put_status(a, r + rn);
		break;
	case CTR_CMD_BEGIN: {
		uint32_t total = n == 4 ? ctr_rd32(arg) : 0;
		if (total < CTR_STORE_HDR + CTR_HDR_LEN || total > a->hal.store_size) { st = CTR_ST_BADARG; break; }
		stop(a);
		a->cfg_err = 0;
		a->uploading = 0;
		if (a->hal.store_erase(a->hal.ctx)) { st = CTR_ST_FLASH; break; }
		a->uploading = 1;
		a->up_total = total;
		a->up_next = 0;
		memset(a->page, 0xFF, CTR_PAGE);
		break;
	}
	case CTR_CMD_DATA: {
		if (!a->uploading || n < 5) { st = CTR_ST_BADARG; break; }
		uint32_t at = ctr_rd32(arg);
		unsigned cnt = n - 4;
		if (at + cnt == a->up_next) break; /* a repeat of the last block: already stored */
		if (at != a->up_next || at + cnt > a->up_total) { st = CTR_ST_BADARG; break; }
		for (unsigned i = 0; i < cnt; i++) {
			a->page[a->up_next % CTR_PAGE] = arg[4 + i];
			a->up_next++;
			if (a->up_next % CTR_PAGE == 0 && flush_page(a, a->up_next)) {
				st = CTR_ST_FLASH;
				a->uploading = 0;
				break;
			}
		}
		break;
	}
	case CTR_CMD_COMMIT: {
		int where = -1, off = 0;
		if (!a->uploading || a->up_next != a->up_total) { st = CTR_ST_BADARG; break; }
		a->uploading = 0;
		if (a->up_next % CTR_PAGE && flush_page(a, a->up_next)) { st = CTR_ST_FLASH; break; }
		st = (uint8_t)start(a, &where, &off);
		wr16(r + rn, (unsigned)where & 0xFFFF); rn += 2;
		wr16(r + rn, (unsigned)off & 0xFFFF); rn += 2;
		break;
	}
	case CTR_CMD_READ: {
		if (n != 5 || arg[4] > 200) { st = CTR_ST_BADARG; break; }
		uint32_t at = ctr_rd32(arg);
		if (at > a->hal.store_size || at + arg[4] > a->hal.store_size) { st = CTR_ST_BADARG; break; }
		memcpy(r + rn, a->hal.store + at, arg[4]); rn += arg[4];
		break;
	}
	case CTR_CMD_MONITOR:
		if (n != 1 || (arg[0] & ~3)) { st = CTR_ST_BADARG; break; }
		if (!a->monitor) { a->mon_head = a->mon_tail = 0; a->mon_lost = 0; }
		a->monitor = arg[0];
		break;
	case CTR_CMD_SEND: {
		ctr_frame f;
		if (n != 15 || arg[0] >= CTR_NBUS || arg[2] > 8) { st = CTR_ST_BADARG; break; }
		if (bus_mode(a, arg[0]) != CTR_CAN_NORMAL) { st = CTR_ST_NOCFG; break; }
		f.bus = arg[0];
		f.flags = arg[1] & (CTR_FF_EXT | CTR_FF_RTR);
		f.dlc = arg[2];
		f.id = ctr_rd32(arg + 3) & ((f.flags & CTR_FF_EXT) ? 0x1FFFFFFFu : 0x7FFu);
		memcpy(f.data, arg + 7, 8);
		if (a->hal.can_tx(a->hal.ctx, &f)) { st = CTR_ST_BUSY; break; }
		if (a->monitor & 2) mon_add(a, &f, 1);
		break;
	}
	case CTR_CMD_VARS:
		if (!a->running) { st = CTR_ST_NOCFG; break; }
		if (n != 2 || arg[1] > 48 || arg[0] + arg[1] > a->eng.nvars) { st = CTR_ST_BADARG; break; }
		for (unsigned i = 0; i < arg[1]; i++, rn += 4) wr32(r + rn, (uint32_t)a->eng.vars[arg[0] + i]);
		break;
	case CTR_CMD_ERASE:
		stop(a);
		a->uploading = 0;
		a->cfg_err = 0;
		if (a->hal.store_erase(a->hal.ctx)) st = CTR_ST_FLASH;
		break;
	case CTR_CMD_REBOOT:
		reboot = 1;
		break;
	default:
		st = CTR_ST_BADCMD;
		break;
	}
	if (st != CTR_ST_OK && q[0] != CTR_CMD_COMMIT) rn = 3;
	r[2] = st;
	send_packet(a, r, rn);
	if (reboot) {
		stop(a);
		a->hal.reboot(a->hal.ctx);
	}
}

void ctr_app_usb_rx(ctr_app *a, const uint8_t *p, int len)
{
	while (len-- > 0) {
		uint8_t c = *p++;
		if (c != 0) {
			if (a->rx_len < sizeof a->rx) a->rx[a->rx_len++] = c; else a->rx_overrun = 1;
			continue;
		}
		if (a->rx_len && !a->rx_overrun) {
			uint8_t d[sizeof a->rx];
			int n = ctr_cobs_decode(a->rx, a->rx_len, d);
			if (n >= 4 && n <= CTR_PKT_MAX && ctr_crc16(d, (unsigned)n - 2) == (d[n - 2] | d[n - 1] << 8))
				command(a, d, (unsigned)n - 2);
		}
		a->rx_len = 0;
		a->rx_overrun = 0;
	}
}
