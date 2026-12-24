#include "ctr.h"
#include <string.h>

/* Built with -DCTR_PARANOID by the fuzz test: every assumption the interpreter makes
 * about checked code is tested as it runs. */
#ifdef CTR_PARANOID
#include <stdlib.h>
#define CTR_ASSERT(x) do { if (!(x)) abort(); } while (0)
#else
#define CTR_ASSERT(x) ((void)0)
#endif

uint16_t ctr_rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
uint32_t ctr_rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

uint32_t ctr_crc32(const uint8_t *p, uint32_t len, uint32_t crc)
{
	crc = ~crc;
	while (len--) {
		crc ^= *p++;
		for (int i = 0; i < 8; i++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

/* ---- signals ---------------------------------------------------------- */

uint32_t ctr_get_le(const uint8_t *d, unsigned start, unsigned len)
{
	uint32_t v = 0;
	for (unsigned i = 0; i < len; i++) {
		unsigned b = start + i;
		CTR_ASSERT(b < 64);
		v |= (uint32_t)((d[b >> 3] >> (b & 7)) & 1) << i;
	}
	return v;
}

void ctr_set_le(uint8_t *d, unsigned start, unsigned len, uint32_t v)
{
	for (unsigned i = 0; i < len; i++) {
		unsigned b = start + i;
		CTR_ASSERT(b < 64);
		uint8_t m = (uint8_t)(1u << (b & 7));
		if ((v >> i) & 1) d[b >> 3] |= m; else d[b >> 3] &= (uint8_t)~m;
	}
}

/* Motorola order as in a DBC file: start is the most significant bit, numbered
 * byte * 8 + bit. The signal runs down to bit 0 of that byte and continues at bit 7 of
 * the next byte. */
static unsigned be_next(unsigned pos) { return (pos & 7) ? pos - 1 : pos + 15; }

int ctr_be_fits(unsigned start, unsigned len)
{
	unsigned pos = start;
	for (unsigned i = 0; i < len; i++) {
		if (pos >= 64) return 0;
		pos = be_next(pos);
	}
	return 1;
}

uint32_t ctr_get_be(const uint8_t *d, unsigned start, unsigned len)
{
	uint32_t v = 0;
	unsigned pos = start;
	for (unsigned i = 0; i < len; i++) {
		CTR_ASSERT(pos < 64);
		v = v << 1 | ((d[pos >> 3] >> (pos & 7)) & 1);
		pos = be_next(pos);
	}
	return v;
}

void ctr_set_be(uint8_t *d, unsigned start, unsigned len, uint32_t v)
{
	unsigned pos = start;
	for (unsigned i = 0; i < len; i++) {
		CTR_ASSERT(pos < 64);
		uint8_t m = (uint8_t)(1u << (pos & 7));
		if ((v >> (len - 1 - i)) & 1) d[pos >> 3] |= m; else d[pos >> 3] &= (uint8_t)~m;
		pos = be_next(pos);
	}
}

uint8_t ctr_crc8(const uint8_t *d, unsigned first, unsigned last, uint8_t poly, uint8_t init,
                 uint8_t xorout)
{
	uint8_t c = init;
	for (unsigned i = first; i <= last; i++) {
		CTR_ASSERT(i < 8);
		c ^= d[i];
		for (int k = 0; k < 8; k++)
			c = (uint8_t)((c & 0x80) ? (c << 1) ^ poly : c << 1);
	}
	return c ^ xorout;
}

/* ---- opcode table ------------------------------------------------------ */

typedef struct { uint8_t nop, pop, push; } opinfo; /* operand bytes, stack in, stack out */

static const opinfo OPS[OP__COUNT] = {
	[OP_HALT] = {0, 0, 0},   [OP_PUSH8] = {1, 0, 1},  [OP_PUSH32] = {4, 0, 1},
	[OP_LOADV] = {1, 0, 1},  [OP_STOREV] = {1, 1, 0}, [OP_LDB] = {0, 1, 1},
	[OP_STB] = {0, 2, 0},    [OP_GETLE] = {2, 0, 1},  [OP_GETBE] = {2, 0, 1},
	[OP_GETLES] = {2, 0, 1}, [OP_GETBES] = {2, 0, 1}, [OP_SETLE] = {2, 1, 0},
	[OP_SETBE] = {2, 1, 0},  [OP_LDID] = {0, 0, 1},   [OP_STID] = {0, 1, 0},
	[OP_LDDLC] = {0, 0, 1},  [OP_STDLC] = {0, 1, 0},  [OP_LDEXT] = {0, 0, 1},
	[OP_STEXT] = {0, 1, 0},
	[OP_ADD] = {0, 2, 1}, [OP_SUB] = {0, 2, 1}, [OP_MUL] = {0, 2, 1}, [OP_DIV] = {0, 2, 1},
	[OP_MOD] = {0, 2, 1}, [OP_AND] = {0, 2, 1}, [OP_OR] = {0, 2, 1},  [OP_XOR] = {0, 2, 1},
	[OP_SHL] = {0, 2, 1}, [OP_SHR] = {0, 2, 1}, [OP_EQ] = {0, 2, 1},  [OP_NE] = {0, 2, 1},
	[OP_LT] = {0, 2, 1},  [OP_LE] = {0, 2, 1},  [OP_GT] = {0, 2, 1},  [OP_GE] = {0, 2, 1},
	[OP_LAND] = {0, 2, 1}, [OP_LOR] = {0, 2, 1}, [OP_MIN] = {0, 2, 1}, [OP_MAX] = {0, 2, 1},
	[OP_NEG] = {0, 1, 1}, [OP_NOT] = {0, 1, 1}, [OP_LNOT] = {0, 1, 1}, [OP_ABS] = {0, 1, 1},
	[OP_DUP] = {0, 1, 2}, [OP_POP] = {0, 1, 0},
	[OP_JMP] = {2, 0, 0}, [OP_JZ] = {2, 1, 0}, [OP_DROP] = {0, 0, 0},
	[OP_AGE] = {1, 0, 1}, [OP_TIME] = {0, 0, 1}, [OP_IN] = {1, 0, 1}, [OP_OUT] = {1, 1, 0},
	[OP_XORSUM] = {2, 0, 1}, [OP_SUM] = {2, 0, 1}, [OP_CRC8] = {5, 0, 1},
};

/* ---- checker ----------------------------------------------------------- */

#define MAX_PENDING 32

static int check_code(const uint8_t *c, unsigned len, unsigned nvars, unsigned nrules, int *off)
{
	struct { uint16_t target; int8_t depth; } pend[MAX_PENDING];
	int npend = 0;
	int depth = 0; /* -1: not reachable by falling through */
	unsigned pc = 0;

	for (;;) {
		for (int i = 0; i < npend;) {
			if (pend[i].target == pc) {
				if (depth >= 0 && depth != pend[i].depth) { *off = (int)pc; return CTR_E_STACK; }
				depth = pend[i].depth;
				pend[i] = pend[--npend];
			} else if (pend[i].target < pc) {
				*off = (int)pc;
				return CTR_E_JUMP; /* lands inside an instruction */
			} else {
				i++;
			}
		}
		if (pc == len) break;
		*off = (int)pc;
		if (depth < 0) return CTR_E_STACK; /* dead code */

		uint8_t op = c[pc];
		if (op >= OP__COUNT) return CTR_E_OPCODE;
		const opinfo *in = &OPS[op];
		if (pc + 1 + in->nop > len) return CTR_E_OPERAND;
		const uint8_t *a = c + pc + 1;
		unsigned next = pc + 1 + in->nop;

		if (depth < in->pop) return CTR_E_STACK;
		depth = depth - in->pop + in->push;
		if (depth > CTR_STACK) return CTR_E_STACK;

		switch (op) {
		case OP_LOADV: case OP_STOREV:
			if (a[0] >= nvars) return CTR_E_OPERAND;
			break;
		case OP_GETLE: case OP_GETLES: case OP_SETLE:
			if (a[1] < 1 || a[1] > 32 || a[0] + a[1] > 64) return CTR_E_OPERAND;
			break;
		case OP_GETBE: case OP_GETBES: case OP_SETBE:
			if (a[1] < 1 || a[1] > 32 || !ctr_be_fits(a[0], a[1])) return CTR_E_OPERAND;
			break;
		case OP_AGE:
			if (a[0] >= nrules) return CTR_E_OPERAND;
			break;
		case OP_IN:
			if (a[0] >= CTR_NIN) return CTR_E_OPERAND;
			break;
		case OP_OUT:
			if (a[0] >= CTR_NOUT) return CTR_E_OPERAND;
			break;
		case OP_XORSUM: case OP_SUM: case OP_CRC8:
			if (a[0] > a[1] || a[1] > 7) return CTR_E_OPERAND;
			break;
		case OP_JMP: case OP_JZ: {
			unsigned t = next + ctr_rd16(a);
			if (t > len) return CTR_E_JUMP;
			if (npend == MAX_PENDING) return CTR_E_JUMP;
			pend[npend].target = (uint16_t)t;
			pend[npend].depth = (int8_t)depth;
			npend++;
			if (op == OP_JMP) depth = -1;
			break;
		}
		case OP_HALT: case OP_DROP:
			depth = -1;
			break;
		default:
			break;
		}
		pc = next;
	}
	return npend ? CTR_E_JUMP : CTR_OK;
}

int ctr_verify(const uint8_t *b, uint32_t len, int *where, int *off)
{
	int w_, o_;
	if (!where) where = &w_;
	if (!off) off = &o_;
	*where = -1;
	*off = 0;

	if (len < CTR_HDR_LEN || len > CTR_MAX_BLOB) return CTR_E_SIZE;
	if (ctr_rd32(b) != CTR_MAGIC) return CTR_E_MAGIC;
	if (ctr_rd16(b + 4) != CTR_VERSION) return CTR_E_VERSION;
	if (ctr_rd32(b + 8) != len) return CTR_E_SIZE;

	uint32_t crc = ctr_crc32(b, 12, 0);
	static const uint8_t zero[4] = {0, 0, 0, 0};
	crc = ctr_crc32(zero, 4, crc);
	crc = ctr_crc32(b + 16, len - 16, crc);
	if (crc != ctr_rd32(b + 12)) return CTR_E_CRC;

	unsigned nvars = b[28], nrules = b[29], code_len = ctr_rd16(b + 30);
	if (nvars > CTR_MAX_VARS || nrules > CTR_MAX_RULES) return CTR_E_LIMITS;
	if (CTR_HDR_LEN + 4u * nvars + (uint32_t)CTR_RULE_LEN * nrules + code_len != len)
		return CTR_E_LAYOUT;
	for (int i = 0; i < CTR_NBUS; i++) {
		uint32_t br = ctr_rd32(b + 16 + 4 * i);
		if (br != 0 && (br < 10000 || br > 1000000)) return CTR_E_BITRATE;
		if (b[26 + i] > 1) return CTR_E_LIMITS;
	}

	const uint8_t *rules = b + CTR_HDR_LEN + 4 * nvars;
	const uint8_t *code = rules + CTR_RULE_LEN * nrules;
	for (unsigned i = 0; i < nrules; i++) {
		const uint8_t *r = rules + CTR_RULE_LEN * i;
		*where = (int)i;
		*off = 0;
		if (r[0] > CTR_RULE_TIMER || r[1] >= CTR_NBUS || r[3] > 8 || (r[2] & ~CTR_RF_EXT))
			return CTR_E_RULE;
		if (ctr_rd32(r + 4) > ((r[2] & CTR_RF_EXT) ? 0x1FFFFFFFu : 0x7FFu)) return CTR_E_RULE;
		if (r[0] == CTR_RULE_TIMER && (ctr_rd32(r + 12) < 1 || ctr_rd32(r + 12) > 3600000u))
			return CTR_E_RULE;
		unsigned co = ctr_rd16(r + 24), cl = ctr_rd16(r + 26);
		if (co + cl > code_len) return CTR_E_RULE;
		int e = check_code(code + co, cl, nvars, nrules, off);
		if (e) return e;
	}
	*where = -1;
	return CTR_OK;
}

const char *ctr_strerror(int e)
{
	static const char *const s[] = {
		"ok", "bad size", "not a configuration", "unsupported version", "CRC mismatch",
		"too many variables or rules", "sections do not add up", "bad rule header",
		"unknown opcode", "operand out of range", "bad jump", "stack error", "bad bit rate"};
	return (e >= 0 && e < (int)(sizeof s / sizeof s[0])) ? s[e] : "unknown error";
}

uint32_t ctr_bitrate(const uint8_t *b, int bus) { return ctr_rd32(b + 16 + 4 * bus); }
int ctr_listen_only(const uint8_t *b, int bus) { return b[24 + bus] & CTR_BUSF_LISTEN; }

/* ---- interpreter ------------------------------------------------------- */

static int32_t sext(uint32_t v, unsigned len)
{
	if (len < 32 && (v >> (len - 1)) & 1) v |= ~0u << len;
	return (int32_t)v;
}

/* Runs one rule on frame w. Returns 1 when the frame is to be sent. The code has been
 * checked by ctr_verify(), so no bounds are tested here. */
static int run(ctr_engine *e, const uint8_t *c, unsigned len, ctr_frame *w)
{
	int32_t st[CTR_STACK + 1];
	int32_t *sp = st; /* points at the next free slot */
	unsigned pc = 0;

	while (pc < len) {
		uint8_t op = c[pc++];
		const uint8_t *a = c + pc;
		CTR_ASSERT(op < OP__COUNT);
		pc += OPS[op].nop;
		CTR_ASSERT(pc <= len);
		CTR_ASSERT(sp - st >= OPS[op].pop && sp - st - OPS[op].pop + OPS[op].push <= CTR_STACK);
		int32_t x, y;
		switch (op) {
		case OP_HALT: return 1;
		case OP_DROP: return 0;
		case OP_PUSH8: *sp++ = (int8_t)a[0]; break;
		case OP_PUSH32: *sp++ = (int32_t)ctr_rd32(a); break;
		case OP_LOADV: CTR_ASSERT(a[0] < e->nvars); *sp++ = e->vars[a[0]]; break;
		case OP_STOREV: CTR_ASSERT(a[0] < e->nvars); e->vars[a[0]] = *--sp; break;
		case OP_LDB: x = sp[-1]; sp[-1] = (x >= 0 && x < 8) ? w->data[x] : 0; break;
		case OP_STB:
			y = *--sp; x = *--sp;
			if (x >= 0 && x < 8) w->data[x] = (uint8_t)y;
			break;
		case OP_GETLE: *sp++ = (int32_t)ctr_get_le(w->data, a[0], a[1]); break;
		case OP_GETBE: *sp++ = (int32_t)ctr_get_be(w->data, a[0], a[1]); break;
		case OP_GETLES: *sp++ = sext(ctr_get_le(w->data, a[0], a[1]), a[1]); break;
		case OP_GETBES: *sp++ = sext(ctr_get_be(w->data, a[0], a[1]), a[1]); break;
		case OP_SETLE: ctr_set_le(w->data, a[0], a[1], (uint32_t)*--sp); break;
		case OP_SETBE: ctr_set_be(w->data, a[0], a[1], (uint32_t)*--sp); break;
		case OP_LDID: *sp++ = (int32_t)w->id; break;
		case OP_STID: w->id = (uint32_t)*--sp; break;
		case OP_LDDLC: *sp++ = w->dlc; break;
		case OP_STDLC: x = *--sp; w->dlc = (uint8_t)(x < 0 ? 0 : x > 8 ? 8 : x); break;
		case OP_LDEXT: *sp++ = (w->flags & CTR_FF_EXT) ? 1 : 0; break;
		case OP_STEXT:
			if (*--sp) w->flags |= CTR_FF_EXT; else w->flags &= (uint8_t)~CTR_FF_EXT;
			break;
#define BIN(expr) y = *--sp; x = sp[-1]; sp[-1] = (int32_t)(expr); break
		case OP_ADD: BIN((uint32_t)x + (uint32_t)y);
		case OP_SUB: BIN((uint32_t)x - (uint32_t)y);
		case OP_MUL: BIN((uint32_t)x * (uint32_t)y);
		case OP_DIV: BIN(y == 0 ? 0 : (y == -1 ? (uint32_t)0 - (uint32_t)x : (uint32_t)(x / y)));
		case OP_MOD: BIN((y == 0 || y == -1) ? 0 : x % y);
		case OP_AND: BIN(x & y);
		case OP_OR: BIN(x | y);
		case OP_XOR: BIN(x ^ y);
		case OP_SHL: BIN((uint32_t)x << (y & 31));
		case OP_SHR: BIN((x < 0) ? ~(~(uint32_t)x >> (y & 31)) : (uint32_t)x >> (y & 31));
		case OP_EQ: BIN(x == y);
		case OP_NE: BIN(x != y);
		case OP_LT: BIN(x < y);
		case OP_LE: BIN(x <= y);
		case OP_GT: BIN(x > y);
		case OP_GE: BIN(x >= y);
		case OP_LAND: BIN(x && y);
		case OP_LOR: BIN(x || y);
		case OP_MIN: BIN(x < y ? x : y);
		case OP_MAX: BIN(x > y ? x : y);
#undef BIN
		case OP_NEG: sp[-1] = (int32_t)((uint32_t)0 - (uint32_t)sp[-1]); break;
		case OP_NOT: sp[-1] = ~sp[-1]; break;
		case OP_LNOT: sp[-1] = !sp[-1]; break;
		case OP_ABS: x = sp[-1]; sp[-1] = x < 0 ? (int32_t)((uint32_t)0 - (uint32_t)x) : x; break;
		case OP_DUP: sp[0] = sp[-1]; sp++; break;
		case OP_POP: sp--; break;
		case OP_JMP: pc += ctr_rd16(a); CTR_ASSERT(pc <= len); break;
		case OP_JZ: if (!*--sp) pc += ctr_rd16(a); CTR_ASSERT(pc <= len); break;
		case OP_AGE: {
			CTR_ASSERT(a[0] < e->nrules);
			uint32_t d = e->now - e->last_run[a[0]];
			*sp++ = (!e->has_run[a[0]] || d > 0x7FFFFFFFu) ? 0x7FFFFFFF : (int32_t)d;
			break;
		}
		case OP_TIME: *sp++ = (int32_t)(e->now & 0x7FFFFFFFu); break;
		case OP_IN: *sp++ = e->hal.get_in ? e->hal.get_in(e->hal.ctx, a[0]) : 0; break;
		case OP_OUT:
			x = *--sp;
			if (e->hal.set_out) e->hal.set_out(e->hal.ctx, a[0], x != 0);
			break;
		case OP_XORSUM: case OP_SUM: {
			uint32_t s = 0;
			CTR_ASSERT(a[1] < 8);
			for (unsigned i = a[0]; i <= a[1]; i++)
				s = (op == OP_SUM) ? s + w->data[i] : s ^ w->data[i];
			*sp++ = (int32_t)s;
			break;
		}
		case OP_CRC8: *sp++ = ctr_crc8(w->data, a[0], a[1], a[2], a[3], a[4]); break;
		default: return 0;
		}
	}
	return 1;
}

static void send(ctr_engine *e, ctr_frame *w)
{
	w->id &= (w->flags & CTR_FF_EXT) ? 0x1FFFFFFFu : 0x7FFu;
	for (unsigned i = w->dlc; i < 8; i++) w->data[i] = 0;
	e->hal.tx(e->hal.ctx, w);
}

void ctr_init(ctr_engine *e, const uint8_t *blob, const ctr_hal *hal, uint32_t now)
{
	memset(e, 0, sizeof *e);
	e->blob = blob;
	e->hal = *hal;
	e->now = now;
	e->nvars = blob[28];
	e->nrules = blob[29];
	e->default_pass[0] = blob[26];
	e->default_pass[1] = blob[27];
	e->rules = blob + CTR_HDR_LEN + 4 * e->nvars;
	e->code = e->rules + CTR_RULE_LEN * e->nrules;
	for (unsigned i = 0; i < e->nvars; i++)
		e->vars[i] = (int32_t)ctr_rd32(blob + CTR_HDR_LEN + 4 * i);
	for (unsigned i = 0; i < e->nrules; i++) {
		const uint8_t *r = e->rules + CTR_RULE_LEN * i;
		if (r[0] == CTR_RULE_TIMER) e->next_due[i] = now + ctr_rd32(r + 12);
	}
}

void ctr_rx(ctr_engine *e, const ctr_frame *f, uint32_t now)
{
	ctr_frame w = *f;
	e->now = now;
	w.bus = (uint8_t)(f->bus ^ 1);

	for (unsigned i = 0; i < e->nrules; i++) {
		const uint8_t *r = e->rules + CTR_RULE_LEN * i;
		if (r[0] != CTR_RULE_RX || r[1] != f->bus) continue;
		if (((r[2] & CTR_RF_EXT) != 0) != ((f->flags & CTR_FF_EXT) != 0)) continue;
		uint32_t mask = ctr_rd32(r + 8);
		if ((f->id & mask) != (ctr_rd32(r + 4) & mask)) continue;

		int keep = run(e, e->code + ctr_rd16(r + 24), ctr_rd16(r + 26), &w);
		e->last_run[i] = now;
		e->has_run[i] = 1;
		if (keep) {
			e->n_rewritten++;
			send(e, &w);
		} else {
			e->n_drop++;
		}
		return;
	}
	if (e->default_pass[f->bus]) {
		e->n_fwd++;
		send(e, &w);
	} else {
		e->n_drop++;
	}
}

void ctr_tick(ctr_engine *e, uint32_t now)
{
	e->now = now;
	for (unsigned i = 0; i < e->nrules; i++) {
		const uint8_t *r = e->rules + CTR_RULE_LEN * i;
		if (r[0] != CTR_RULE_TIMER) continue;
		if ((int32_t)(now - e->next_due[i]) < 0) continue;
		uint32_t period = ctr_rd32(r + 12);
		e->next_due[i] += period;
		if ((int32_t)(now - e->next_due[i]) >= 0) e->next_due[i] = now + period; /* fell behind */

		ctr_frame w;
		w.id = ctr_rd32(r + 4);
		w.bus = r[1];
		w.flags = (r[2] & CTR_RF_EXT) ? CTR_FF_EXT : 0;
		w.dlc = r[3];
		memcpy(w.data, r + 16, 8);
		if (run(e, e->code + ctr_rd16(r + 24), ctr_rd16(r + 26), &w)) {
			e->last_run[i] = now;
			e->has_run[i] = 1;
			e->n_generated++;
			send(e, &w);
		}
	}
}
