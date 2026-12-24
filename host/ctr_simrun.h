/* Running a candump -L log through the rule interpreter on the PC. Shared by "cantr sim"
 * and the GUI's Simulate page so that the two cannot disagree. No global state. */
#ifndef CTR_SIMRUN_H
#define CTR_SIMRUN_H

#include "../core/ctr.h"

#define CTR_LOG_LINE 256 /* read logs with fgets() into a buffer of this size */

/* candump notation: "123#DEADBEEF", "18DAF110#02", "123#R". Returns 0 on success. */
int parse_frame_text(const char *s, ctr_frame *f);
void format_frame_text(const ctr_frame *f, char *out); /* out: at least 32 bytes */

enum {
	CTR_LOG_BAD = -1, /* not a classic CAN candump -L line */
	CTR_LOG_SKIP = 0, /* comment, blank, or a frame the module sent (marked T) */
	CTR_LOG_FRAME = 1
};

/* Parses one log line. For CTR_LOG_FRAME fills the time in microseconds, the interface
 * name and the frame (f->bus is left 0: the caller maps the interface to a bus). */
int ctr_log_parse_line(const char *line, long long *t_us, char iface[32], ctr_frame *f);

typedef struct {
	/* Both are called from inside ctr_simrun_to() / ctr_simrun_rx(); now_ms is the
	 * simulated time since the first frame. */
	void (*tx)(void *ctx, uint32_t now_ms, const ctr_frame *f);
	void (*out)(void *ctx, uint32_t now_ms, int n, int on); /* only when an output changes */
	void *ctx;
} ctr_simrun_cb;

typedef struct {
	ctr_engine eng; /* the counters n_fwd, n_drop, ... are the totals of the run */
	const uint8_t *blob;
	ctr_simrun_cb cb;
	int32_t in[CTR_NIN];
	int out[CTR_NOUT];
	long long t0_us; /* time of the first frame */
	uint32_t now_ms;
	int started;
} ctr_simrun;

/* blob must have passed ctr_verify() (ctr_compile() output has) and stay valid. */
void ctr_simrun_init(ctr_simrun *s, const uint8_t *blob, const int32_t in_mv[CTR_NIN], const ctr_simrun_cb *cb);

/* Moves simulated time to t_us, running the timed rules on the way. The first call starts
 * the engine. Time never goes backwards. */
void ctr_simrun_to(ctr_simrun *s, long long t_us);

/* A frame arrives now. Ignored when its bus has no bit rate, as on the module. */
void ctr_simrun_rx(ctr_simrun *s, const ctr_frame *f);

/* The present simulated time on the log's clock, in microseconds. */
long long ctr_simrun_us(const ctr_simrun *s);

#endif
