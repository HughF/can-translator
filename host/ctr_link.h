/* The PC side of the module's USB protocol: framing, transactions, status decoding and
 * the stored image. Shared by cantr and cantr-gui. No global state: everything lives in
 * a ctr_link owned by the caller, which must be used from one thread at a time. */
#ifndef CTR_LINK_H
#define CTR_LINK_H

#include "serial.h"
#include "../core/ctr_proto.h"
#include <stddef.h>

#define CTR_LINK_RXBUF  (CTR_PKT_MAX + 16)
#define CTR_LINK_CHUNK  192 /* bytes per DATA / READ request */

#define CTR_LINK_NOREPLY   (-1) /* the module did not answer, or the port has gone */
#define CTR_LINK_CANCELLED (-2) /* cancelled() said so */

typedef struct {
	serial *port; /* not owned: the caller opens and closes it */
	uint8_t seq;
	uint8_t rxbuf[CTR_LINK_RXBUF];
	unsigned rxlen;
	uint8_t in[512]; /* bytes read from the port and not yet looked at */
	int in_pos, in_len;
	/* Optional hooks, called on the thread that calls the ctr_link function. */
	void (*on_monitor)(void *ctx, const uint8_t *rec); /* one CTR_MON_REC record */
	int (*cancelled)(void *ctx);                       /* non-zero: give up */
	void *ctx;
} ctr_link;

/* Clears *l and attaches it to an open port. Set the hooks afterwards. */
void ctr_link_init(ctr_link *l, serial *port);

/* Reads until one whole good packet has arrived. out: CTR_LINK_RXBUF bytes. Returns its
 * length without the CRC, 0 when nothing came for timeout_ms, -1 when the port has gone. */
int ctr_link_read_packet(ctr_link *l, uint8_t *out, int timeout_ms);

/* Hands the records of a CTR_PKT_MON packet to on_monitor. */
void ctr_link_monitor_packet(ctr_link *l, const uint8_t *pkt, int n);

/* Sends a command and waits for its reply, tries times in all, timeout_ms each. Returns the
 * status byte (CTR_ST_xxx) or CTR_LINK_NOREPLY / CTR_LINK_CANCELLED. reply (NULL, or
 * CTR_PKT_MAX bytes) and rn get the reply payload. Monitor packets that arrive meanwhile
 * go to on_monitor. */
int ctr_link_transact(ctr_link *l, int cmd, const uint8_t *arg, unsigned n, uint8_t *reply, int *rn,
                      int timeout_ms, int tries);

/* Text for a value returned by ctr_link_transact(). buf is used only for some values. */
const char *ctr_link_status_text(int st, char *buf, size_t cap);

typedef struct {
	int proto, running;
	uint32_t area, max_blob;
	char version[64];
} ctr_hello;

/* 0 on success, -1 when the payload is too short. */
int ctr_hello_decode(const uint8_t *p, int n, ctr_hello *h);

typedef struct {
	uint32_t bitrate;    /* 0 while nothing is running */
	uint8_t mode;        /* CTR_CAN_OFF / LISTEN / NORMAL */
	uint8_t state;       /* 0 active, 1 warning, 2 passive, 3 bus-off */
	uint8_t tec, rec;
	uint32_t rx, tx, rx_lost, tx_lost, busoff, errors;
} ctr_bus_status;

typedef struct {
	uint32_t uptime_ms;
	uint8_t running, cfg_err /* 0, or CTR_ST_xxx */, monitor, out_state /* bit 0 = out1 */;
	int32_t in_mv[CTR_NIN]; /* in1, in2, vin */
	uint32_t n_fwd, n_rewritten, n_drop, n_generated, mon_lost;
	ctr_bus_status bus[CTR_NBUS];
} ctr_status;

#define CTR_STATUS_LEN 104

/* Decodes the reply to CTR_CMD_STATUS. 0 on success, -1 when it is too short. */
int ctr_status_decode(const uint8_t *p, int n, ctr_status *s);

/* Decodes one monitor record. */
void ctr_mon_decode(const uint8_t *rec, uint32_t *ts_ms, int *tx, ctr_frame *f);

/* The stored image: header, compiled rules, rule text. img: CTR_STORE_HDR + blob_len +
 * text_len bytes. */
void ctr_image_build(uint8_t *img, const uint8_t *blob, uint32_t blob_len, const char *text,
                     uint32_t text_len);

typedef void (*ctr_progress_fn)(void *ctx, uint32_t done, uint32_t total);

typedef struct {
	int begin_ms, begin_tries;
	int data_ms, data_tries;
	int commit_ms, commit_tries;
} ctr_upload_times;

enum { CTR_UP_BEGIN, CTR_UP_DATA, CTR_UP_COMMIT };

/* BEGIN, DATA..., COMMIT. Returns the status of the last request; *stage says which one it
 * was. After a COMMIT the reply payload (rule i16, offset i16) is in reply / rn. */
int ctr_link_upload(ctr_link *l, const uint8_t *img, uint32_t total, const ctr_upload_times *t,
                    uint8_t *reply, int *rn, int *stage, ctr_progress_fn progress, void *progress_ctx);

/* Reads n (at most CTR_LINK_CHUNK) bytes of the stored image from offset at. Returns
 * CTR_ST_OK only when all n bytes arrived. */
int ctr_link_read(ctr_link *l, uint32_t at, uint8_t *out, unsigned n, int timeout_ms, int tries);

#endif
