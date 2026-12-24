/* CAN translator application layer: configuration storage, USB protocol and traffic
 * monitor. Portable: the firmware and the PC-side fake module both build it and supply
 * a ctr_app_hal. */
#ifndef CTR_PROTO_H
#define CTR_PROTO_H

#include "ctr.h"

#define CTR_PROTO_VERSION 1
#define CTR_FW_VERSION    "0.1"

/* Stored image: 16-byte header, the compiled configuration, then the rule text it was
 * compiled from (so it can be read back from the module).
 *  0 u32 magic "CTRS"   4 u32 blob_len   8 u32 text_len   12 u32 crc32(blob + text) */
#define CTR_STORE_MAGIC 0x53525443u
#define CTR_STORE_HDR   16
#define CTR_PAGE        256

/* Packets: COBS-encoded, ended by a zero byte.
 * Request:  cmd, seq, payload..., crc16 (low byte first)
 * Reply:    cmd | 0x80, seq, status, payload..., crc16
 * Monitor:  CTR_PKT_MON, 0, records..., crc16   (sent unasked while the monitor is on) */
#define CTR_PKT_MAX 250 /* decoded bytes including the CRC */

enum {
	CTR_CMD_HELLO = 0x01,   /* -> proto u8, flags u8 (bit0 running), area u32, max_blob u32, version text */
	CTR_CMD_STATUS = 0x02,  /* -> see ctr_proto.c: put_status() */
	CTR_CMD_BEGIN = 0x03,   /* total u32. Stops translation and erases the store. */
	CTR_CMD_DATA = 0x04,    /* offset u32, bytes. Offsets must follow on from each other. */
	CTR_CMD_COMMIT = 0x05,  /* -> rule i16, offset i16 when the configuration is refused */
	CTR_CMD_READ = 0x06,    /* offset u32, len u8 -> bytes of the stored image */
	CTR_CMD_MONITOR = 0x08, /* mode u8: 0 off, 1 received frames, 3 received and sent */
	CTR_CMD_SEND = 0x09,    /* bus u8, flags u8, dlc u8, id u32, data[8] */
	CTR_CMD_VARS = 0x0A,    /* first u8, count u8 -> i32... */
	CTR_CMD_ERASE = 0x0C,
	CTR_CMD_REBOOT = 0x0D,
	CTR_PKT_MON = 0x40,
};

enum {
	CTR_ST_OK = 0, CTR_ST_BADCMD, CTR_ST_BADARG, CTR_ST_FLASH, CTR_ST_NOCFG, CTR_ST_BUSY,
	CTR_ST_VERIFY = 0x10 /* + CTR_E_xxx */
};

#define CTR_MON_REC 18 /* ts u32, info u8, dlc u8, id u32, data[8] */
#define CTR_MI_BUS 1
#define CTR_MI_TX  2
#define CTR_MI_EXT 4
#define CTR_MI_RTR 8

enum { CTR_CAN_OFF = 0, CTR_CAN_LISTEN = 1, CTR_CAN_NORMAL = 2 };

typedef struct {
	uint8_t state; /* 0 active, 1 warning, 2 passive, 3 bus-off */
	uint8_t tec, rec;
	uint32_t rx, tx, rx_lost, tx_lost, busoff, errors;
} ctr_can_stats;

typedef struct {
	void *ctx;
	const uint8_t *store;  /* start of the stored image, readable as memory */
	uint32_t store_size;   /* multiple of CTR_PAGE */
	int (*store_erase)(void *ctx);
	int (*store_write)(void *ctx, uint32_t off, const uint8_t *page); /* one CTR_PAGE at a page offset */
	int (*usb_write)(void *ctx, const uint8_t *p, int len);            /* all or nothing; 1 when taken */
	void (*can_config)(void *ctx, int bus, uint32_t bitrate, int mode);
	int (*can_tx)(void *ctx, const ctr_frame *f);                      /* 0 queued, -1 no room */
	void (*can_stats)(void *ctx, int bus, ctr_can_stats *s);
	void (*set_out)(void *ctx, int n, int on);
	int32_t (*get_in)(void *ctx, int n);
	void (*reboot)(void *ctx);
} ctr_app_hal;

#define CTR_MON_RING 128

typedef struct {
	ctr_app_hal hal;
	ctr_engine eng;
	uint8_t running;      /* a checked configuration is translating */
	uint8_t cfg_err;      /* why not: 0 none stored, else CTR_ST_xxx from the last check */
	uint8_t monitor;
	uint8_t out_state;
	uint32_t now;

	/* upload */
	uint8_t uploading;
	uint32_t up_total, up_next;
	uint8_t page[CTR_PAGE];

	/* packet receive */
	uint8_t rx[CTR_PKT_MAX + 8];
	uint16_t rx_len;
	uint8_t rx_overrun;

	/* monitor ring */
	uint8_t mon[CTR_MON_RING][CTR_MON_REC];
	uint16_t mon_head, mon_tail;
	uint32_t mon_lost;
} ctr_app;

void ctr_app_init(ctr_app *a, const ctr_app_hal *hal, uint32_t now_ms);
void ctr_app_can_rx(ctr_app *a, const ctr_frame *f, uint32_t now_ms);
void ctr_app_usb_rx(ctr_app *a, const uint8_t *p, int len);
void ctr_app_poll(ctr_app *a, uint32_t now_ms);

/* CAN bit timing for a bxCAN-style controller clocked at clk: fills *btr with the
 * prescaler and segment fields (silent and loop-back bits clear) for a sample point near
 * 80 %. Returns the bit-rate error in units of 0.01 %, or -1 when nothing usable exists. */
#define CTR_CAN_CLOCK 48000000u /* the module's CAN clock; the PC tool warns from this */
int ctr_can_timing(uint32_t clk, uint32_t bitrate, uint32_t *btr);

/* Shared with the PC tool. */
uint16_t ctr_crc16(const uint8_t *p, unsigned len);
unsigned ctr_cobs_encode(const uint8_t *in, unsigned len, uint8_t *out); /* out: len + len/254 + 2, includes the final zero */
int ctr_cobs_decode(const uint8_t *in, unsigned len, uint8_t *out);      /* in: without the final zero; returns length or -1 */
/* Checks a stored image. Returns CTR_ST_OK and the blob position, or a status code. */
int ctr_store_check(const uint8_t *img, uint32_t area, const uint8_t **blob, uint32_t *blob_len,
                    uint32_t *text_len, int *where, int *off);

#endif
