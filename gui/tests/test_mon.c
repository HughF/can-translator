#include "cg_mon.h"
#include "test.h"

static cg_rec rec(uint32_t ts, int tx, int bus, uint32_t id, int ext, int dlc, const char *data)
{
	cg_rec r;
	memset(&r, 0, sizeof r);
	r.ts_ms = ts;
	r.tx = (uint8_t)tx;
	r.f.bus = (uint8_t)bus;
	r.f.id = id;
	r.f.flags = ext ? CTR_FF_EXT : 0;
	r.f.dlc = (uint8_t)dlc;
	memcpy(r.f.data, data, (size_t)dlc);
	return r;
}

int main(void)
{
	char err[256], line[64];
	t_tmp();
	cg_mon *m = cg_mon_new();
	CHECK(m != NULL);

	cg_rec r = rec(1000, 0, 1, 0x300, 0, 2, "\x01\x02");
	cg_mon_add(m, &r, 50000);
	r = rec(1005, 0, 0, 0x280, 0, 3, "\x01\x02\x03");
	cg_mon_add(m, &r, 50005);
	r = rec(1105, 0, 0, 0x280, 0, 3, "\x01\x09\x03");
	cg_mon_add(m, &r, 50105);
	r = rec(1205, 0, 0, 0x280, 0, 4, "\x01\x09\x03\x00");
	cg_mon_add(m, &r, 50205);
	r = rec(1206, 0, 0, 0x280, 1, 0, "");
	cg_mon_add(m, &r, 50206);
	r = rec(1207, 1, 0, 0x280, 0, 0, "");
	cg_mon_add(m, &r, 50207);
	CHECK(cg_mon_rows(m) == 4);
	const cg_row *q = cg_mon_row(m, 0);
	CHECK(q->bus == 0 && !q->ext && q->id == 0x280 && !q->tx && q->count == 3 && q->dlc == 4);
	CHECK(q->period_ms > 99.0f && q->period_ms < 101.0f && q->last_ts_ms == 1205 && q->last_host_ms == 50205);
	CHECK(q->changed_ms[0] == 0 && q->changed_ms[1] == 50105 && q->changed_ms[2] == 0 && q->changed_ms[3] == 50205);
	CHECK(cg_mon_row(m, 1)->tx && cg_mon_row(m, 2)->ext && cg_mon_row(m, 3)->bus == 1);
	CHECK(cg_mon_row(m, 4) == NULL && cg_mon_row(m, -1) == NULL);

	/* filter */
	cg_filter f;
	CHECK(cg_filter_parse("", &f) == 0 && cg_filter_match(&f, 1, 0x1FFFFFFF));
	CHECK(cg_filter_parse(" 0x280 ", &f) == 0 && f.lo == 0x280 && f.hi == 0x280);
	CHECK(cg_filter_parse("200-2ff", &f) == 0 && cg_filter_match(&f, 0, 0x280) && !cg_filter_match(&f, 0, 0x300));
	f.bus = 1;
	CHECK(!cg_filter_match(&f, 0, 0x280) && cg_filter_match(&f, 1, 0x280));
	CHECK(cg_filter_parse("zz", &f) == -1 && cg_filter_match(&f, 0, 5));
	CHECK(cg_filter_parse("300-200", &f) == -1 && cg_filter_parse("1 2", &f) == -1);

	/* trace, window, pause */
	CHECK(cg_mon_trace_len(m) == 6 && cg_mon_trace_get(m, 0)->ts_ms == 1000 && !cg_mon_trace_get(m, 6));
	const cg_rec *win[4];
	int total;
	cg_filter_parse("280", &f);
	CHECK(cg_mon_trace_window(m, &f, 0, win, 3, &total) == 3 && total == 5);
	CHECK(win[0]->ts_ms == 1205 && win[2]->ts_ms == 1207);
	CHECK(cg_mon_trace_window(m, &f, 3, win, 4, NULL) == 2 && win[0]->ts_ms == 1005 && win[1]->ts_ms == 1105);
	cg_mon_set_paused(m, 1);
	cg_mon_add(m, &r, 50300);
	CHECK(cg_mon_paused(m) && cg_mon_trace_len(m) == 6 && cg_mon_row(m, 1)->count == 2);
	cg_mon_set_paused(m, 0);

	/* save: the form cantr monitor prints and cantr sim reads; T lines are not loaded */
	r = rec(12345, 1, 1, 0x18FF0001, 1, 2, "\xAB\x00");
	cg_mon_format(&r, line, sizeof line);
	CHECK(!strcmp(line, "(12.345000) can1 18FF0001#AB00 T"));
	const char *p = t_path("x.log");
	CHECK(cg_mon_save(m, p, NULL, err, sizeof err) == 0);
	cg_log log;
	CHECK(cg_log_load(&log, p, NULL, NULL, err, sizeof err) == 0);
	CHECK(log.n == 5 && log.skipped == 0);
	CHECK(log.e[0].t_us == 1000000 && log.e[0].f.bus == 1 && log.e[0].f.id == 0x300 && log.e[0].f.dlc == 2);
	CHECK(log.e[4].t_us == 1206000 && (log.e[4].f.flags & CTR_FF_EXT) && log.e[4].f.dlc == 0);
	CHECK(log.e[1].f.data[2] == 3 && log.e[1].line == 2);
	cg_log_free(&log);
	cg_filter_parse("300", &f);
	CHECK(cg_mon_save(m, p, &f, err, sizeof err) == 0);
	CHECK(cg_log_load(&log, p, "can1", "vcan9", err, sizeof err) == 0 && log.n == 1 && log.e[0].f.bus == 0);
	cg_log_free(&log);
	t_write(p, "# c\n\njunk\n(1.000001) can7 123#00\n(2.000000) can0 123#R\n(3.000000) can0 123##100\n");
	CHECK(cg_log_load(&log, p, NULL, NULL, err, sizeof err) == 0 && log.n == 1 && log.skipped == 3);
	CHECK(log.e[0].f.flags == CTR_FF_RTR && log.e[0].line == 5);
	cg_log_free(&log);
	CHECK(cg_log_load(&log, t_path("none"), NULL, NULL, err, sizeof err) == -1 && *err && !log.e);
	CHECK(cg_mon_save(m, t_path("no/dir"), NULL, err, sizeof err) == -1);

	/* bounds: the trace is a ring, the table has a limit */
	cg_mon_clear(m);
	CHECK(cg_mon_rows(m) == 0 && cg_mon_trace_len(m) == 0);
	for (uint32_t i = 0; i < CG_MON_TRACE + 100; i++) {
		r = rec(i, 0, 0, (i * 7919) % 3000, 1, 1, "x");
		cg_mon_add(m, &r, i);
	}
	CHECK(cg_mon_trace_len(m) == CG_MON_TRACE && cg_mon_trace_get(m, 0)->ts_ms == 100);
	CHECK(cg_mon_trace_get(m, CG_MON_TRACE - 1)->ts_ms == CG_MON_TRACE + 99);
	CHECK(cg_mon_rows(m) == CG_MON_MAX_ROWS && cg_mon_rows_dropped(m) > 0);
	int sorted = 1;
	for (int i = 1; i < cg_mon_rows(m); i++) sorted &= cg_mon_row(m, i - 1)->id < cg_mon_row(m, i)->id;
	CHECK(sorted);
	cg_mon_trace_clear(m);
	CHECK(cg_mon_trace_len(m) == 0 && cg_mon_rows(m) == CG_MON_MAX_ROWS);
	cg_mon_free(m);
	t_rmdir();
	return t_done("test_mon");
}
