/* Fuzz test of the configuration checker.
 *
 * Takes good configurations, damages them at random, repairs the CRC so the damage gets
 * past the first check, and asks ctr_verify() for a verdict. Whatever it accepts is then
 * run with random traffic. The interpreter is built with CTR_PARANOID, so any accepted
 * configuration that makes it step outside its limits aborts the test.
 *
 * usage: fuzz [iterations] [seed] */
#include "../host/ctr_compile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

static void tx(void *c, const ctr_frame *f) { (void)c; if (f->dlc > 8 || f->bus > 1) abort(); }
static void out(void *c, int n, int on) { (void)c; (void)on; if (n < 0 || n >= CTR_NOUT) abort(); }
static int32_t in(void *c, int n) { (void)c; if (n < 0 || n >= CTR_NIN) abort(); return (int32_t)rnd(); }

static void fix_crc(uint8_t *b, uint32_t len)
{
	memset(b + 12, 0, 4);
	uint32_t c = ctr_crc32(b, len, 0);
	for (int i = 0; i < 4; i++) b[12 + i] = (uint8_t)(c >> (8 * i));
}

static const char *const SEEDS[] = {
	"bus a 500000\nbus b 500000\nvar x\nvar y = 5\n"
	"on a 0x100 as r\n x = le(3,17) + sbe(7,9)\n if x > 3\n  d[x] = y\n  if y\n   drop\n  end\n else\n  be(63,8) = x\n end\n"
	" d[7] = crc8(0,6,0x1D,0xFF,0xFF) ^ xorsum(1,5) ^ sum(0,7)\n"
	"every 3 ms send b 0x1FFFFFFF ext dlc 8 data 01 02 03\n if age(r) > 100\n  skip\n end\n"
	" d[0] = map(x, 1: 2, 3: y, -4: in1, vin)\n out1 = x % y\n out2 = x / y << 3 >> y\n id = -id\n dlc = x\n ext = !ext\n",
	"bus a 125000\non a 0x400\n if d[0] == 1\n  d[1] = 0x14\n end\n",
};

/* Directed cases for limits that random damage rarely reaches. Builds a one-rule
 * configuration around the given code and returns the checker's verdict. */
static int verdict(const uint8_t *code, unsigned n)
{
	static uint8_t b[CTR_HDR_LEN + CTR_RULE_LEN + 256];
	uint32_t len = CTR_HDR_LEN + CTR_RULE_LEN + n;
	memset(b, 0, sizeof b);
	b[0] = 'C'; b[1] = 'T'; b[2] = 'R'; b[3] = '1';
	b[4] = CTR_VERSION;
	b[8] = (uint8_t)len; b[9] = (uint8_t)(len >> 8);
	b[16] = 0x20; b[17] = 0xA1; b[18] = 0x07; /* 500000 */
	b[29] = 1;
	b[30] = (uint8_t)n;
	uint8_t *r = b + CTR_HDR_LEN;
	r[8] = 0xFF; r[9] = 0x07;
	r[26] = (uint8_t)n;
	memcpy(r + CTR_RULE_LEN, code, n);
	fix_crc(b, len);
	return ctr_verify(b, len, NULL, NULL);
}

static int directed(void)
{
	uint8_t c[64];
	int bad = 0;
#define WANT(cond, what) do { if (!(cond)) { fprintf(stderr, "directed: %s\n", what); bad = 1; } } while (0)
	for (int i = 0; i < 17; i++) { c[2 * i] = OP_PUSH8; c[2 * i + 1] = 1; }
	WANT(verdict(c, 32) == CTR_OK, "16 values on the stack must be accepted");
	WANT(verdict(c, 34) == CTR_E_STACK, "17 values on the stack must be rejected");
	c[0] = OP_POP;
	WANT(verdict(c, 1) == CTR_E_STACK, "pop from an empty stack must be rejected");
	c[0] = OP_PUSH8; c[1] = 0; c[2] = OP_JZ; c[3] = 1; c[4] = 0; c[5] = OP_PUSH8; c[6] = OP_POP; c[7] = OP_POP;
	WANT(verdict(c, 8) == CTR_E_JUMP, "jump into the middle of an instruction must be rejected");
	c[0] = OP_JMP; c[1] = 9; c[2] = 0;
	WANT(verdict(c, 3) == CTR_E_JUMP, "jump past the end must be rejected");
	c[0] = OP_JMP; c[1] = 0xFD; c[2] = 0xFF; /* would be a backward jump if distances were signed */
	WANT(verdict(c, 3) == CTR_E_JUMP, "wrapped jump must be rejected");
	c[0] = OP_HALT; c[1] = OP_PUSH8; c[2] = 0;
	WANT(verdict(c, 3) == CTR_E_STACK, "code after halt must be rejected");
	c[0] = OP_PUSH8; c[1] = 0; c[2] = OP_JZ; c[3] = 2; c[4] = 0; c[5] = OP_PUSH8; c[6] = 1; c[7] = OP_POP;
	WANT(verdict(c, 8) == CTR_E_STACK, "branches that meet with different stack depths must be rejected");
	c[0] = OP_GETLE; c[1] = 60; c[2] = 8;
	WANT(verdict(c, 3) == CTR_E_OPERAND, "signal past bit 63 must be rejected");
	c[0] = OP__COUNT;
	WANT(verdict(c, 1) == CTR_E_OPCODE, "unknown opcode must be rejected");
	c[0] = OP_PUSH32; c[1] = 0;
	WANT(verdict(c, 2) == CTR_E_OPERAND, "cut-off operand must be rejected");
#undef WANT
	return bad;
}

int main(int argc, char **argv)
{
	long iters = argc > 1 ? atol(argv[1]) : 200000;
	rs = argc > 2 ? (uint32_t)atol(argv[2]) : 12345;
	if (!rs) rs = 1;
	static ctr_compiled seed[2];
	static uint8_t b[CTR_MAX_BLOB];
	static ctr_engine e;
	ctr_hal hal = {tx, out, in, NULL};
	long accepted = 0;

	if (directed()) return 1;

	for (int i = 0; i < 2; i++)
		if (ctr_compile(SEEDS[i], &seed[i])) { fprintf(stderr, "seed %d: %s\n", i, seed[i].err); return 1; }

	for (long it = 0; it < iters; it++) {
		ctr_compiled *s = &seed[rnd() & 1];
		uint32_t len = s->len;
		memcpy(b, s->blob, len);
		int n = 1 + (int)(rnd() % 4);
		for (int k = 0; k < n; k++) {
			uint32_t at = rnd() % len;
			switch (rnd() % 4) {
			case 0: b[at] = (uint8_t)rnd(); break;
			case 1: b[at] ^= (uint8_t)(1u << (rnd() & 7)); break;
			case 2: b[at] = (uint8_t)(rnd() % OP__COUNT); break;
			default: b[at] = (uint8_t)(b[at] + (rnd() % 5) - 2); break;
			}
		}
		if ((rnd() & 15) == 0) len -= rnd() % 8; /* truncated */
		if ((rnd() & 3) != 0) {                   /* usually keep the length field honest */
			for (int i = 0; i < 4; i++) b[8 + i] = (uint8_t)(len >> (8 * i));
		}
		fix_crc(b, len);
		if (ctr_verify(b, len, NULL, NULL) != CTR_OK) continue;
		accepted++;
		ctr_init(&e, b, &hal, 0);
		uint32_t now = 0;
		for (int k = 0; k < 40; k++) {
			ctr_frame f;
			memset(&f, 0, sizeof f);
			f.bus = rnd() & 1;
			f.flags = (rnd() & 1) ? CTR_FF_EXT : 0;
			f.id = (rnd() & 3) ? ((rnd() & 1) ? 0x100 : 0x400) : rnd() & 0x1FFFFFFF;
			if (!(f.flags & CTR_FF_EXT)) f.id &= 0x7FF;
			f.dlc = (uint8_t)(rnd() % 9);
			for (int i = 0; i < 8; i++) f.data[i] = (uint8_t)rnd();
			now += rnd() % 5;
			ctr_rx(&e, &f, now);
			ctr_tick(&e, now);
		}
	}
	printf("fuzz: %ld damaged configurations, %ld accepted by the checker and run, no faults\n", iters, accepted);
	return 0;
}
