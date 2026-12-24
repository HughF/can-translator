/* CAN translator core: configuration format, checker and rule interpreter.
 * Portable C99, no hardware access. Built into the firmware and the PC tool. */
#ifndef CTR_H
#define CTR_H

#include <stdint.h>
#include <stddef.h>

#define CTR_MAGIC      0x31525443u /* "CTR1" */
#define CTR_VERSION    1
#define CTR_MAX_VARS   64
#define CTR_MAX_RULES  96
#define CTR_STACK      16
#define CTR_MAX_BLOB   16384
#define CTR_NBUS       2
#define CTR_NIN        3 /* in1, in2, vin (millivolts) */
#define CTR_NOUT       2

#define CTR_HDR_LEN    32
#define CTR_RULE_LEN   28

/* Header, little-endian:
 *  0 u32 magic        4 u16 version     6 u16 reserved
 *  8 u32 total_len   12 u32 crc32 (computed with this field as zero)
 * 16 u32 bitrate[2]  24 u8 busflags[2]  26 u8 default_pass[2] (index = source bus)
 * 28 u8 nvars        29 u8 nrules       30 u16 code_len
 * then nvars * i32 initial values, nrules * rule (28 bytes), code.
 *
 * Rule:
 *  0 u8 type   1 u8 bus (source for RX, destination for TIMER)   2 u8 flags   3 u8 dlc
 *  4 u32 id    8 u32 mask   12 u32 period_ms   16 u8 data[8]
 * 24 u16 code_off (from start of code)   26 u16 code_len */

#define CTR_BUSF_LISTEN 1

enum { CTR_RULE_RX = 0, CTR_RULE_TIMER = 1 };
#define CTR_RF_EXT 1

#define CTR_FF_EXT 1
#define CTR_FF_RTR 2

typedef struct {
	uint32_t id;
	uint8_t bus;
	uint8_t flags;
	uint8_t dlc;
	uint8_t data[8];
} ctr_frame;

/* Opcodes. Operand bytes follow the opcode as listed. */
enum {
	OP_HALT = 0,
	OP_PUSH8,   /* i8 */
	OP_PUSH32,  /* i32 */
	OP_LOADV,   /* u8 var */
	OP_STOREV,  /* u8 var */
	OP_LDB,     /* idx -> byte (0 when idx is outside 0..7) */
	OP_STB,     /* idx val -> */
	OP_GETLE,   /* u8 start, u8 len */
	OP_GETBE,
	OP_GETLES,  /* sign-extended */
	OP_GETBES,
	OP_SETLE,   /* u8 start, u8 len; val -> */
	OP_SETBE,
	OP_LDID, OP_STID, OP_LDDLC, OP_STDLC, OP_LDEXT, OP_STEXT,
	OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
	OP_AND, OP_OR, OP_XOR, OP_SHL, OP_SHR,
	OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE,
	OP_LAND, OP_LOR, OP_MIN, OP_MAX,
	OP_NEG, OP_NOT, OP_LNOT, OP_ABS,
	OP_DUP, OP_POP,
	OP_JMP,     /* u16 forward distance from the end of this instruction */
	OP_JZ,      /* u16; cond -> */
	OP_DROP,    /* do not send this frame; ends the rule */
	OP_AGE,     /* u8 rule; -> ms since that rule last ran */
	OP_TIME,    /* -> ms since start */
	OP_IN,      /* u8 n; -> millivolts */
	OP_OUT,     /* u8 n; val -> */
	OP_XORSUM,  /* u8 first, u8 last; -> */
	OP_SUM,     /* u8 first, u8 last; -> */
	OP_CRC8,    /* u8 first, u8 last, u8 poly, u8 init, u8 xorout; -> */
	OP__COUNT
};

enum {
	CTR_OK = 0,
	CTR_E_SIZE, CTR_E_MAGIC, CTR_E_VERSION, CTR_E_CRC, CTR_E_LIMITS, CTR_E_LAYOUT,
	CTR_E_RULE, CTR_E_OPCODE, CTR_E_OPERAND, CTR_E_JUMP, CTR_E_STACK, CTR_E_BITRATE
};

typedef struct {
	void (*tx)(void *ctx, const ctr_frame *f);
	void (*set_out)(void *ctx, int n, int on);
	int32_t (*get_in)(void *ctx, int n);
	void *ctx;
} ctr_hal;

typedef struct {
	const uint8_t *blob;
	const uint8_t *rules;
	const uint8_t *code;
	uint8_t nvars, nrules;
	uint8_t default_pass[CTR_NBUS];
	int32_t vars[CTR_MAX_VARS];
	uint32_t last_run[CTR_MAX_RULES];
	uint32_t next_due[CTR_MAX_RULES];
	uint8_t has_run[CTR_MAX_RULES];
	uint32_t now;
	ctr_hal hal;
	uint32_t n_fwd, n_drop, n_rewritten, n_generated;
} ctr_engine;

uint32_t ctr_crc32(const uint8_t *p, uint32_t len, uint32_t crc);
uint32_t ctr_rd32(const uint8_t *p);
uint16_t ctr_rd16(const uint8_t *p);

/* Complete check of a configuration. Returns CTR_OK or an error; *where gets the rule
 * index (or -1) and *off the code offset of the fault when they are not NULL. */
int ctr_verify(const uint8_t *blob, uint32_t len, int *where, int *off);
const char *ctr_strerror(int e);

/* blob must stay valid and must already have passed ctr_verify(). */
void ctr_init(ctr_engine *e, const uint8_t *blob, const ctr_hal *hal, uint32_t now_ms);
void ctr_rx(ctr_engine *e, const ctr_frame *f, uint32_t now_ms);
void ctr_tick(ctr_engine *e, uint32_t now_ms);

uint32_t ctr_bitrate(const uint8_t *blob, int bus);
int ctr_listen_only(const uint8_t *blob, int bus);

/* Signal access, shared with the PC tool. */
uint32_t ctr_get_le(const uint8_t *d, unsigned start, unsigned len);
uint32_t ctr_get_be(const uint8_t *d, unsigned start, unsigned len);
void ctr_set_le(uint8_t *d, unsigned start, unsigned len, uint32_t v);
void ctr_set_be(uint8_t *d, unsigned start, unsigned len, uint32_t v);
int ctr_be_fits(unsigned start, unsigned len);
uint8_t ctr_crc8(const uint8_t *d, unsigned first, unsigned last, uint8_t poly, uint8_t init,
                 uint8_t xorout);

#endif
