/* Compiler for the rule language. See docs/LANGUAGE.md. */
#include "ctr_compile.h"
#include <ctype.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TOK 128
#define MAX_CODE 12000
#define MAX_NEST 16

typedef struct { char s[32]; int word; } token; /* word: identifier or number */

typedef struct {
	uint8_t type, bus, flags, dlc;
	uint32_t id, mask, period;
	uint8_t data[8];
	unsigned code_off, code_len;
} rule;

typedef struct {
	ctr_compiled *out;
	jmp_buf fail;
	int line;
	token tok[MAX_TOK];
	int ntok, pos;

	uint32_t bitrate[2];
	uint8_t busflags[2], pass[2];
	int32_t var_init[CTR_MAX_VARS];
	rule rules[CTR_MAX_RULES];
	int nrules_total; /* from the first pass */
	uint8_t code[MAX_CODE];
	unsigned ncode;

	int cur; /* rule being compiled, -1 at top level */
	int reach;
	struct { int jz, jmp, has_else, then_reach, line; } blk[MAX_NEST];
	int nblk;
} cc;

static void fail(cc *c, const char *fmt, ...)
{
	va_list ap;
	int n = snprintf(c->out->err, sizeof c->out->err, "line %d: ", c->line);
	va_start(ap, fmt);
	vsnprintf(c->out->err + n, sizeof c->out->err - (size_t)n, fmt, ap);
	va_end(ap);
	longjmp(c->fail, 1);
}

/* ---- lexer ------------------------------------------------------------- */

static void lex(cc *c, const char *p, const char *end)
{
	static const char *const two[] = {"==", "!=", "<=", ">=", "<<", ">>", "&&", "||"};
	c->ntok = c->pos = 0;
	while (p < end) {
		if (*p == '#') break;
		if (isspace((unsigned char)*p)) { p++; continue; }
		if (c->ntok == MAX_TOK) fail(c, "line too long");
		token *t = &c->tok[c->ntok++];
		t->word = 0;
		if (isalnum((unsigned char)*p) || *p == '_') {
			int n = 0;
			while (p < end && (isalnum((unsigned char)*p) || *p == '_')) {
				if (n == 31) fail(c, "word too long");
				t->s[n++] = *p++;
			}
			t->s[n] = 0;
			t->word = 1;
			continue;
		}
		t->s[0] = *p; t->s[1] = 0;
		if (p + 1 < end)
			for (unsigned i = 0; i < sizeof two / sizeof two[0]; i++)
				if (p[0] == two[i][0] && p[1] == two[i][1]) { strcpy(t->s, two[i]); break; }
		p += strlen(t->s);
	}
}

static const char *peek(cc *c) { return c->pos < c->ntok ? c->tok[c->pos].s : ""; }
static int at_end(cc *c) { return c->pos >= c->ntok; }
static int is(cc *c, const char *s) { return !at_end(c) && !strcmp(peek(c), s); }
static int accept(cc *c, const char *s) { if (is(c, s)) { c->pos++; return 1; } return 0; }
static void expect(cc *c, const char *s)
{
	if (!accept(c, s)) fail(c, "expected '%s' but found '%s'", s, at_end(c) ? "end of line" : peek(c));
}
static void expect_end(cc *c)
{
	if (!at_end(c)) fail(c, "unexpected '%s'", peek(c));
}

static int parse_num(const char *s, int64_t *v, int base_hint)
{
	char *e;
	if (!isdigit((unsigned char)s[0]) && !base_hint) return 0;
	if (base_hint == 16) *v = (int64_t)strtoull(s, &e, 16);
	else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) *v = (int64_t)strtoull(s + 2, &e, 2);
	else *v = (int64_t)strtoull(s, &e, 0);
	return *e == 0 && e != s;
}

static int64_t number(cc *c, const char *what)
{
	int64_t v;
	int neg = accept(c, "-");
	if (at_end(c) || !c->tok[c->pos].word || !parse_num(peek(c), &v, 0))
		fail(c, "expected %s but found '%s'", what, at_end(c) ? "end of line" : peek(c));
	c->pos++;
	return neg ? -v : v;
}

static int64_t number_in(cc *c, const char *what, int64_t lo, int64_t hi)
{
	int64_t v = number(c, what);
	if (v < lo || v > hi) fail(c, "%s must be %lld to %lld", what, (long long)lo, (long long)hi);
	return v;
}

static const char *ident(cc *c, const char *what)
{
	if (at_end(c) || !c->tok[c->pos].word || isdigit((unsigned char)peek(c)[0]))
		fail(c, "expected %s but found '%s'", what, at_end(c) ? "end of line" : peek(c));
	return c->tok[c->pos++].s;
}

static int bus(cc *c)
{
	const char *s = ident(c, "bus a or b");
	if (!strcmp(s, "a") || !strcmp(s, "A")) return 0;
	if (!strcmp(s, "b") || !strcmp(s, "B")) return 1;
	fail(c, "bus must be a or b, not '%s'", s);
	return 0;
}

/* ---- names ------------------------------------------------------------- */

static const char *const RESERVED[] = {
	"id", "dlc", "ext", "ms", "in1", "in2", "vin", "out1", "out2", "d", "le", "be", "sle",
	"sbe", "age", "min", "max", "abs", "xorsum", "sum", "crc8", "map", "if", "else", "end",
	"drop", "skip", "on", "every", "var", "bus", "pass", "send", "as", "mask", "data", "a", "b"};

static int reserved(const char *s)
{
	for (unsigned i = 0; i < sizeof RESERVED / sizeof RESERVED[0]; i++)
		if (!strcmp(s, RESERVED[i])) return 1;
	return 0;
}

static int find_var(cc *c, const char *s)
{
	for (int i = 0; i < c->out->nvars; i++)
		if (!strcmp(c->out->var_name[i], s)) return i;
	return -1;
}

static int find_rule(cc *c, const char *s)
{
	for (int i = 0; i < c->nrules_total; i++)
		if (!strcmp(c->out->rule_name[i], s)) return i;
	return -1;
}

/* ---- code generation --------------------------------------------------- */

static void emit(cc *c, int b)
{
	if (c->ncode == MAX_CODE) fail(c, "configuration too large");
	c->code[c->ncode++] = (uint8_t)b;
}
static void emit2(cc *c, int op, int a) { emit(c, op); emit(c, a); }
static void emit3(cc *c, int op, int a, int b) { emit(c, op); emit(c, a); emit(c, b); }

static void push_const(cc *c, int64_t v)
{
	if (v < -2147483648LL || v > 4294967295LL) fail(c, "number does not fit in 32 bits");
	if (v >= -128 && v <= 127) { emit2(c, OP_PUSH8, (int)(v & 0xFF)); return; }
	emit(c, OP_PUSH32);
	for (int i = 0; i < 4; i++) emit(c, (int)((v >> (8 * i)) & 0xFF));
}

static int emit_jump(cc *c, int op)
{
	emit3(c, op, 0, 0);
	return (int)c->ncode - 2;
}

static void patch(cc *c, int at)
{
	unsigned d = c->ncode - ((unsigned)at + 2);
	c->code[at] = (uint8_t)d;
	c->code[at + 1] = (uint8_t)(d >> 8);
}

/* ---- expressions ------------------------------------------------------- */

static void expr(cc *c);

static void bits_args(cc *c, int big, int *start, int *len)
{
	expect(c, "(");
	*start = (int)number_in(c, "start bit", 0, 63);
	expect(c, ",");
	*len = (int)number_in(c, "length", 1, 32);
	expect(c, ")");
	if (big ? !ctr_be_fits((unsigned)*start, (unsigned)*len) : *start + *len > 64)
		fail(c, "signal runs past the end of the frame");
}

static void range_args(cc *c, int *first, int *last)
{
	*first = (int)number_in(c, "first byte", 0, 7);
	expect(c, ",");
	*last = (int)number_in(c, "last byte", 0, 7);
	if (*first > *last) fail(c, "first byte is after last byte");
}

static void primary(cc *c)
{
	int64_t v;
	if (accept(c, "(")) { expr(c); expect(c, ")"); return; }
	if (at_end(c) || !c->tok[c->pos].word) fail(c, "expected a value but found '%s'", at_end(c) ? "end of line" : peek(c));
	if (isdigit((unsigned char)peek(c)[0])) {
		if (!parse_num(peek(c), &v, 0)) fail(c, "bad number '%s'", peek(c));
		c->pos++;
		push_const(c, v);
		return;
	}
	const char *s = c->tok[c->pos++].s;
	int a, b;
	if (!strcmp(s, "d")) { expect(c, "["); expr(c); expect(c, "]"); emit(c, OP_LDB); }
	else if (!strcmp(s, "le")) { bits_args(c, 0, &a, &b); emit3(c, OP_GETLE, a, b); }
	else if (!strcmp(s, "be")) { bits_args(c, 1, &a, &b); emit3(c, OP_GETBE, a, b); }
	else if (!strcmp(s, "sle")) { bits_args(c, 0, &a, &b); emit3(c, OP_GETLES, a, b); }
	else if (!strcmp(s, "sbe")) { bits_args(c, 1, &a, &b); emit3(c, OP_GETBES, a, b); }
	else if (!strcmp(s, "id")) emit(c, OP_LDID);
	else if (!strcmp(s, "dlc")) emit(c, OP_LDDLC);
	else if (!strcmp(s, "ext")) emit(c, OP_LDEXT);
	else if (!strcmp(s, "ms")) emit(c, OP_TIME);
	else if (!strcmp(s, "in1")) emit2(c, OP_IN, 0);
	else if (!strcmp(s, "in2")) emit2(c, OP_IN, 1);
	else if (!strcmp(s, "vin")) emit2(c, OP_IN, 2);
	else if (!strcmp(s, "age")) {
		expect(c, "(");
		const char *n = ident(c, "a rule name");
		int r = find_rule(c, n);
		if (r < 0) fail(c, "no rule is named '%s' (add 'as %s' to an 'on' or 'every' line)", n, n);
		expect(c, ")");
		emit2(c, OP_AGE, r);
	} else if (!strcmp(s, "min") || !strcmp(s, "max")) {
		int op = s[1] == 'i' ? OP_MIN : OP_MAX;
		expect(c, "("); expr(c); expect(c, ","); expr(c); expect(c, ")");
		emit(c, op);
	} else if (!strcmp(s, "abs")) {
		expect(c, "("); expr(c); expect(c, ")");
		emit(c, OP_ABS);
	} else if (!strcmp(s, "xorsum") || !strcmp(s, "sum")) {
		int op = s[0] == 'x' ? OP_XORSUM : OP_SUM;
		expect(c, "("); range_args(c, &a, &b); expect(c, ")");
		emit3(c, op, a, b);
	} else if (!strcmp(s, "crc8")) {
		expect(c, "("); range_args(c, &a, &b);
		emit3(c, OP_CRC8, a, b);
		expect(c, ","); emit(c, (int)number_in(c, "polynomial", 0, 255));
		expect(c, ","); emit(c, (int)number_in(c, "initial value", 0, 255));
		expect(c, ","); emit(c, (int)number_in(c, "final XOR", 0, 255));
		expect(c, ")");
	} else if (!strcmp(s, "map")) {
		/* map(x, k: v, k: v, ..., default) */
		int ends[64], nend = 0;
		expect(c, "("); expr(c); expect(c, ",");
		for (;;) {
			/* a case is "number :"; anything else is the default */
			int save = c->pos, is_case = 0;
			if (accept(c, "-") || 1) {
				if (!at_end(c) && c->tok[c->pos].word && isdigit((unsigned char)peek(c)[0]) &&
				    c->pos + 1 < c->ntok && !strcmp(c->tok[c->pos + 1].s, ":"))
					is_case = 1;
			}
			c->pos = save;
			if (!is_case) break;
			int64_t k = number(c, "case value");
			expect(c, ":");
			emit(c, OP_DUP);
			push_const(c, k);
			emit(c, OP_EQ);
			int jz = emit_jump(c, OP_JZ);
			emit(c, OP_POP);
			expr(c);
			if (nend == 64) fail(c, "too many cases in map()");
			ends[nend++] = emit_jump(c, OP_JMP);
			patch(c, jz);
			expect(c, ",");
		}
		emit(c, OP_POP);
		expr(c);
		expect(c, ")");
		for (int i = 0; i < nend; i++) patch(c, ends[i]);
	} else {
		int vi = find_var(c, s);
		if (vi < 0) fail(c, "'%s' is not a variable (declare it with 'var %s')", s, s);
		emit2(c, OP_LOADV, vi);
	}
}

static void unary(cc *c)
{
	if (accept(c, "-")) { unary(c); emit(c, OP_NEG); }
	else if (accept(c, "~")) { unary(c); emit(c, OP_NOT); }
	else if (accept(c, "!")) { unary(c); emit(c, OP_LNOT); }
	else primary(c);
}

static const struct { const char *s; int prec, op; } BINOPS[] = {
	{"||", 1, OP_LOR}, {"&&", 2, OP_LAND}, {"|", 3, OP_OR}, {"^", 4, OP_XOR}, {"&", 5, OP_AND},
	{"==", 6, OP_EQ}, {"!=", 6, OP_NE}, {"<", 7, OP_LT}, {"<=", 7, OP_LE}, {">", 7, OP_GT},
	{">=", 7, OP_GE}, {"<<", 8, OP_SHL}, {">>", 8, OP_SHR}, {"+", 9, OP_ADD}, {"-", 9, OP_SUB},
	{"*", 10, OP_MUL}, {"/", 10, OP_DIV}, {"%", 10, OP_MOD}};

static void binary(cc *c, int min_prec)
{
	unary(c);
	for (;;) {
		int k = -1;
		for (unsigned i = 0; i < sizeof BINOPS / sizeof BINOPS[0]; i++)
			if (is(c, BINOPS[i].s)) k = (int)i;
		if (k < 0 || BINOPS[k].prec < min_prec) return;
		c->pos++;
		binary(c, BINOPS[k].prec + 1);
		emit(c, BINOPS[k].op);
	}
}

static void expr(cc *c) { binary(c, 1); }

/* ---- statements -------------------------------------------------------- */

static void statement(cc *c)
{
	if (is(c, "end")) {
		c->pos++;
		if (!c->nblk) fail(c, "'end' without 'if'");
		c->nblk--;
		if (c->blk[c->nblk].has_else) {
			if (c->blk[c->nblk].jmp >= 0) patch(c, c->blk[c->nblk].jmp);
			c->reach = c->reach || c->blk[c->nblk].then_reach;
		} else {
			patch(c, c->blk[c->nblk].jz);
			c->reach = 1;
		}
		expect_end(c);
		return;
	}
	if (is(c, "else")) {
		c->pos++;
		if (!c->nblk || c->blk[c->nblk - 1].has_else) fail(c, "'else' without 'if'");
		c->blk[c->nblk - 1].has_else = 1;
		c->blk[c->nblk - 1].then_reach = c->reach;
		c->blk[c->nblk - 1].jmp = c->reach ? emit_jump(c, OP_JMP) : -1;
		patch(c, c->blk[c->nblk - 1].jz);
		c->reach = 1;
		expect_end(c);
		return;
	}
	if (!c->reach) fail(c, "this line can never run: it follows 'drop'");

	if (accept(c, "if")) {
		if (c->nblk == MAX_NEST) fail(c, "'if' nested too deeply");
		expr(c);
		c->blk[c->nblk].jz = emit_jump(c, OP_JZ);
		c->blk[c->nblk].jmp = -1;
		c->blk[c->nblk].has_else = 0;
		c->blk[c->nblk].line = c->line;
		c->nblk++;
	} else if (accept(c, "drop") || accept(c, "skip")) {
		emit(c, OP_DROP);
		c->reach = 0;
	} else if (accept(c, "d")) {
		expect(c, "["); expr(c); expect(c, "]"); expect(c, "="); expr(c);
		emit(c, OP_STB);
	} else if (is(c, "le") || is(c, "be")) {
		int big = peek(c)[0] == 'b', a, b;
		c->pos++;
		bits_args(c, big, &a, &b);
		expect(c, "="); expr(c);
		emit3(c, big ? OP_SETBE : OP_SETLE, a, b);
	} else if (accept(c, "id")) { expect(c, "="); expr(c); emit(c, OP_STID); }
	else if (accept(c, "dlc")) { expect(c, "="); expr(c); emit(c, OP_STDLC); }
	else if (accept(c, "ext")) { expect(c, "="); expr(c); emit(c, OP_STEXT); }
	else if (accept(c, "out1")) { expect(c, "="); expr(c); emit2(c, OP_OUT, 0); }
	else if (accept(c, "out2")) { expect(c, "="); expr(c); emit2(c, OP_OUT, 1); }
	else {
		const char *s = ident(c, "a statement");
		int vi = find_var(c, s);
		if (vi < 0) fail(c, "'%s' is not a variable (declare it with 'var %s')", s, s);
		expect(c, "="); expr(c);
		emit2(c, OP_STOREV, vi);
	}
	expect_end(c);
}

static void close_rule(cc *c)
{
	if (c->cur < 0) return;
	if (c->nblk) {
		c->line = c->blk[c->nblk - 1].line;
		fail(c, "'if' has no 'end'");
	}
	c->rules[c->cur].code_len = c->ncode - c->rules[c->cur].code_off;
	c->cur = -1;
}

static void open_rule(cc *c, int index)
{
	c->cur = index;
	c->rules[index].code_off = c->ncode;
	c->reach = 1;
	c->nblk = 0;
	c->out->rule_line[index] = c->line;
}

static void opt_name(cc *c)
{
	if (accept(c, "as")) ident(c, "a name"); /* recorded by the first pass */
}

static uint32_t can_id(cc *c, int *ext)
{
	uint32_t id = (uint32_t)number_in(c, "CAN ID", 0, 0x1FFFFFFF);
	*ext = accept(c, "ext");
	if (!*ext && id > 0x7FF) fail(c, "ID 0x%X needs 'ext' (29-bit)", id);
	return id;
}

static int top_level(cc *c, int *next_rule)
{
	if (is(c, "bus")) {
		c->pos++;
		int b = bus(c);
		c->bitrate[b] = (uint32_t)number_in(c, "bit rate", 10000, 1000000);
		if (accept(c, "listen")) c->busflags[b] |= CTR_BUSF_LISTEN;
	} else if ((is(c, "pass") || is(c, "drop")) && c->ntok >= 4) {
		int p = peek(c)[0] == 'p';
		c->pos++;
		int from = bus(c);
		expect(c, ">");
		if (bus(c) == from) fail(c, "use a>b or b>a");
		c->pass[from] = (uint8_t)p;
	} else if (is(c, "var")) {
		c->pos++;
		const char *s = ident(c, "a variable name");
		if (reserved(s)) fail(c, "'%s' is a reserved word", s);
		if (find_var(c, s) >= 0) fail(c, "variable '%s' is declared twice", s);
		if (c->out->nvars == CTR_MAX_VARS) fail(c, "too many variables (limit %d)", CTR_MAX_VARS);
		int vi = c->out->nvars++;
		strcpy(c->out->var_name[vi], s);
		if (accept(c, "=")) {
			int64_t v = number(c, "a number");
			if (v < -2147483648LL || v > 4294967295LL) fail(c, "number does not fit in 32 bits");
			c->var_init[vi] = (int32_t)v;
		}
	} else if (is(c, "on")) {
		c->pos++;
		close_rule(c);
		rule *r = &c->rules[*next_rule];
		int ext;
		r->type = CTR_RULE_RX;
		r->bus = (uint8_t)bus(c);
		r->id = can_id(c, &ext);
		r->flags = ext ? CTR_RF_EXT : 0;
		r->mask = ext ? 0x1FFFFFFF : 0x7FF;
		if (accept(c, "mask")) r->mask = (uint32_t)number_in(c, "mask", 0, 0x1FFFFFFF);
		opt_name(c);
		open_rule(c, (*next_rule)++);
	} else if (is(c, "every")) {
		c->pos++;
		close_rule(c);
		rule *r = &c->rules[*next_rule];
		int ext;
		r->type = CTR_RULE_TIMER;
		r->period = (uint32_t)number_in(c, "period in ms", 1, 3600000);
		expect(c, "ms");
		expect(c, "send");
		r->bus = (uint8_t)bus(c);
		r->id = can_id(c, &ext);
		r->flags = ext ? CTR_RF_EXT : 0;
		r->dlc = 8;
		if (accept(c, "dlc")) r->dlc = (uint8_t)number_in(c, "dlc", 0, 8);
		if (accept(c, "data")) {
			int n = 0;
			int64_t v;
			while (!at_end(c) && !is(c, "as")) {
				if (n == 8) fail(c, "more than 8 data bytes");
				if (!c->tok[c->pos].word || !parse_num(peek(c), &v, 16) || v > 255)
					fail(c, "'%s' is not a hex byte", peek(c));
				r->data[n++] = (uint8_t)v;
				c->pos++;
			}
		}
		opt_name(c);
		open_rule(c, (*next_rule)++);
	} else {
		return 0;
	}
	expect_end(c);
	return 1;
}

/* First pass: count the rules and record their names so age() can refer forwards. */
static void scan_rules(cc *c, const char *src)
{
	const char *p = src;
	c->line = 0;
	while (*p) {
		const char *e = strchr(p, '\n');
		if (!e) e = p + strlen(p);
		c->line++;
		lex(c, p, e);
		if (is(c, "on") || is(c, "every")) {
			if (c->nrules_total == CTR_MAX_RULES) fail(c, "too many rules (limit %d)", CTR_MAX_RULES);
			int r = c->nrules_total++;
			for (int i = 1; i + 1 < c->ntok; i++) {
				if (strcmp(c->tok[i].s, "as")) continue;
				const char *n = c->tok[i + 1].s;
				if (reserved(n)) fail(c, "'%s' is a reserved word", n);
				if (find_rule(c, n) >= 0) fail(c, "rule name '%s' is used twice", n);
				strcpy(c->out->rule_name[r], n);
			}
		}
		p = *e ? e + 1 : e;
	}
}

static void wr32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

int ctr_compile(const char *src, ctr_compiled *out)
{
	cc *c = calloc(1, sizeof *c);
	if (!c) return -1;
	memset(out, 0, sizeof *out);
	c->out = out;
	c->cur = -1;
	c->pass[0] = c->pass[1] = 1;

	if (setjmp(c->fail)) { free(c); return -1; }

	scan_rules(c, src);

	int next_rule = 0;
	const char *p = src;
	c->line = 0;
	while (*p) {
		const char *e = strchr(p, '\n');
		if (!e) e = p + strlen(p);
		c->line++;
		lex(c, p, e);
		if (c->ntok && !top_level(c, &next_rule)) {
			if (c->cur < 0) fail(c, "'%s' is not inside an 'on' or 'every' rule", peek(c));
			statement(c);
		}
		p = *e ? e + 1 : e;
	}
	c->line++;
	close_rule(c);
	for (int i = 0; i < out->nvars; i++)
		for (int r = 0; r < next_rule; r++)
			if (!strcmp(out->var_name[i], out->rule_name[r])) {
				c->line = out->rule_line[r];
				fail(c, "'%s' is both a variable and a rule name", out->var_name[i]);
			}
	if (!c->bitrate[0] && !c->bitrate[1]) fail(c, "no 'bus' line: give the bit rate of at least one bus");

	out->nrules = next_rule;
	uint32_t len = CTR_HDR_LEN + 4u * (uint32_t)out->nvars + (uint32_t)CTR_RULE_LEN * (uint32_t)next_rule + c->ncode;
	if (len > CTR_MAX_BLOB) fail(c, "configuration too large (%u bytes, limit %u)", len, CTR_MAX_BLOB);

	uint8_t *b = out->blob;
	wr32(b, CTR_MAGIC);
	wr16(b + 4, CTR_VERSION);
	wr32(b + 8, len);
	wr32(b + 16, c->bitrate[0]);
	wr32(b + 20, c->bitrate[1]);
	b[24] = c->busflags[0]; b[25] = c->busflags[1];
	b[26] = c->pass[0]; b[27] = c->pass[1];
	b[28] = (uint8_t)out->nvars; b[29] = (uint8_t)next_rule;
	wr16(b + 30, c->ncode);
	uint8_t *q = b + CTR_HDR_LEN;
	for (int i = 0; i < out->nvars; i++, q += 4) wr32(q, (uint32_t)c->var_init[i]);
	for (int i = 0; i < next_rule; i++, q += CTR_RULE_LEN) {
		rule *r = &c->rules[i];
		q[0] = r->type; q[1] = r->bus; q[2] = r->flags; q[3] = r->dlc;
		wr32(q + 4, r->id); wr32(q + 8, r->mask); wr32(q + 12, r->period);
		memcpy(q + 16, r->data, 8);
		wr16(q + 24, r->code_off); wr16(q + 26, r->code_len);
	}
	memcpy(q, c->code, c->ncode);
	uint32_t crc = ctr_crc32(b, len, 0); /* crc field is still zero */
	wr32(b + 12, crc);
	out->len = len;

	int where, off;
	int e = ctr_verify(b, len, &where, &off);
	if (e) {
		c->line = where >= 0 ? out->rule_line[where] : 0;
		fail(c, "internal error: compiled output failed its check (%s, rule %d, offset %d)",
		     ctr_strerror(e), where, off);
	}
	free(c);
	return 0;
}
