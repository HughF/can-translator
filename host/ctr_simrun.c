/* See ctr_simrun.h. */
#include "ctr_simrun.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int parse_frame_text(const char *s, ctr_frame *f)
{
	const char *h = strchr(s, '#');
	if (!h || h == s || h - s > 8) return -1;
	memset(f, 0, sizeof *f);
	char *e;
	f->id = (uint32_t)strtoul(s, &e, 16);
	if (e != h) return -1;
	if (h - s > 3) f->flags |= CTR_FF_EXT;
	if (f->id > ((f->flags & CTR_FF_EXT) ? 0x1FFFFFFFu : 0x7FFu)) return -1;
	h++;
	if (*h == 'R') { f->flags |= CTR_FF_RTR; return 0; }
	if (*h == '#') return -1; /* CAN FD frame */
	while (isxdigit((unsigned char)h[0])) {
		if (!isxdigit((unsigned char)h[1]) || f->dlc == 8) return -1;
		char b[3] = {h[0], h[1], 0};
		f->data[f->dlc++] = (uint8_t)strtoul(b, NULL, 16);
		h += 2;
		if (*h == '.') h++;
	}
	return (*h == 0 || isspace((unsigned char)*h)) ? 0 : -1;
}

void format_frame_text(const ctr_frame *f, char *out)
{
	out += sprintf(out, (f->flags & CTR_FF_EXT) ? "%08X#" : "%03X#", f->id);
	if (f->flags & CTR_FF_RTR) { strcpy(out, "R"); return; }
	for (int i = 0; i < f->dlc; i++) out += sprintf(out, "%02X", f->data[i]);
}

int ctr_log_parse_line(const char *line, long long *t_us, char iface[32], ctr_frame *f)
{
	long long sec, us;
	char txt[64];
	if (line[0] == '#' || line[0] == '\n') return CTR_LOG_SKIP;
	if (strstr(line, " T\n")) return CTR_LOG_SKIP; /* a frame the module sent, from "monitor --tx" */
	if (sscanf(line, " (%lld.%6lld) %31s %63s", &sec, &us, iface, txt) != 4 || parse_frame_text(txt, f))
		return CTR_LOG_BAD;
	*t_us = sec * 1000000 + us;
	return CTR_LOG_FRAME;
}

static void run_tx(void *ctx, const ctr_frame *f)
{
	ctr_simrun *s = ctx;
	if (s->cb.tx) s->cb.tx(s->cb.ctx, s->now_ms, f);
}

static void run_out(void *ctx, int n, int on)
{
	ctr_simrun *s = ctx;
	if (s->out[n] == on) return;
	s->out[n] = on;
	if (s->cb.out) s->cb.out(s->cb.ctx, s->now_ms, n, on);
}

static int32_t run_in(void *ctx, int n) { return ((ctr_simrun *)ctx)->in[n]; }

void ctr_simrun_init(ctr_simrun *s, const uint8_t *blob, const int32_t in_mv[CTR_NIN], const ctr_simrun_cb *cb)
{
	memset(s, 0, sizeof *s);
	s->blob = blob;
	s->cb = *cb;
	for (int i = 0; i < CTR_NIN; i++) s->in[i] = in_mv[i];
}

void ctr_simrun_to(ctr_simrun *s, long long t_us)
{
	if (!s->started) {
		ctr_hal hal = {run_tx, run_out, run_in, s};
		s->t0_us = t_us;
		ctr_init(&s->eng, s->blob, &hal, 0);
		s->started = 1;
	}
	if (t_us < ctr_simrun_us(s)) t_us = ctr_simrun_us(s);
	uint32_t target = (uint32_t)((t_us - s->t0_us) / 1000);
	while (s->now_ms < target) {
		s->now_ms++;
		ctr_tick(&s->eng, s->now_ms);
	}
}

void ctr_simrun_rx(ctr_simrun *s, const ctr_frame *f)
{
	if (s->started && ctr_bitrate(s->blob, f->bus)) ctr_rx(&s->eng, f, s->now_ms);
}

long long ctr_simrun_us(const ctr_simrun *s) { return s->t0_us + (long long)s->now_ms * 1000; }
