/* cg_sim must print exactly what "cantr sim" prints for the same rules and log. */
#include "cg_doc.h"
#include "cg_sim.h"
#include "test.h"

static char buf[CG_DOC_MAX];
static cg_compiled c;
static char a[1 << 20], b[1 << 20];

static size_t slurp(FILE *f, char *out, size_t cap)
{
	size_t n = fread(out, 1, cap - 1, f);
	out[n] = 0;
	return n;
}

static void compare(const char *root, const char *ctr, const char *logpath, int all, const int32_t *in)
{
	char cmd[2048], err[256];
	cg_doc d;
	cg_log log;
	cg_sim s;
	CHECK(cg_doc_load(&d, ctr, buf, sizeof buf, err, sizeof err) == 0);
	CHECK(cg_doc_compile(buf, &c));
	CHECK(cg_log_load(&log, logpath, NULL, NULL, err, sizeof err) == 0);
	CHECK(cg_sim_run(&s, c.blob, &log, in, err, sizeof err) == 0);

	snprintf(cmd, sizeof cmd, "'%s/host/cantr' sim '%s' '%s' --in1 %d --in2 %d --vin %d%s 2>'%s'", root, ctr,
	         logpath, (int)in[0], (int)in[1], (int)in[2], all ? " --all" : "", t_path("stderr"));
	FILE *p = popen(cmd, "r");
	slurp(p, a, sizeof a);
	CHECK(pclose(p) == 0);

	FILE *f = fopen(t_path("out"), "w+b");
	cg_sim_print(&s, f, NULL, NULL, all);
	rewind(f);
	slurp(f, b, sizeof b);
	fclose(f);
	if (strcmp(a, b)) printf("differs for %s %s\n--- cantr\n%.600s\n--- cg_sim\n%.600s\n", ctr, logpath, a, b);
	CHECK(!strcmp(a, b));
	CHECK(*a);

	/* and the totals cantr reports on stderr */
	char want[256], got[256];
	f = fopen(t_path("stderr"), "r");
	got[0] = 0;
	while (fgets(want, sizeof want, f))
		if (strstr(want, "frames in")) memcpy(got, want, sizeof got);
	fclose(f);
	int n = snprintf(want, sizeof want, "%u frames in, %u out: %u passed unchanged, %u through a rule, %u dropped, %u generated",
	                 s.n_in, s.n_out, s.passed, s.ruled, s.dropped, s.generated);
	CHECK(!strncmp(got, want, (size_t)n));
	cg_sim_free(&s);
	cg_log_free(&log);
}

int main(int argc, char **argv)
{
	CHECK(argc == 2);
	const char *root = argv[1];
	const int32_t def[3] = {0, 0, 13800}, other[3] = {5000, 12000, 9000};
	t_tmp();

	const char *cases[] = {"citm02", "gearbox", "signals"};
	for (int i = 0; i < 3; i++) {
		char ctr[1024], log[1024];
		snprintf(ctr, sizeof ctr, "%s/tests/cases/%s.ctr", root, cases[i]);
		snprintf(log, sizeof log, "%s/tests/cases/%s.log", root, cases[i]);
		for (int all = 0; all < 2; all++) compare(root, ctr, log, all, def);
		compare(root, ctr, log, 1, other);
	}

	/* outputs changed by inputs, timed rules that skip after setting one, gaps,
	 * time going backwards, T lines, a bus that is off */
	char ctr[256], log[256];
	strcpy(ctr, t_path("t.ctr"));
	strcpy(log, t_path("t.log"));
	t_write(ctr, "bus a 500000\nvar n\n"
	             "on a 0x100\n    out2 = 1\n    out1 = d[0] & 1\n    out2 = 0\n"
	             "on a 0x200\n    drop\n"
	             "every 7 ms send b 0x10\n    n = n + 1\n    out1 = n & 1\n    skip\n"
	             "every 7 ms send a 0x11 dlc 2\n    d[0] = n\n    d[1] = in1 / 100\n"
	             "every 25 ms send a 0x12\n    if vin > 10000\n        skip\n    end\n");
	t_write(log, "(100.000500) can0 100#01\n(100.003000) can0 200#00\n(100.050000) can1 123#11\n"
	             "(100.051000) can0 100#00 T\n(100.040000) can0 100#02\n(100.200000) can0 7FF#R\n");
	for (int all = 0; all < 2; all++) compare(root, ctr, log, all, other);

	/* row flags */
	char err[256];
	cg_doc d;
	cg_log l;
	cg_sim s;
	t_write(ctr, "bus a 500000\nbus b 500000\non a 0x1\n    d[0] = 9\non a 0x2\n    drop\nevery 10 ms send a 0x3\n");
	t_write(log, "(1.000000) can0 001#00\n(1.001000) can0 002#00\n(1.002000) can0 004#00\n(1.015000) can0 001#09\n");
	CHECK(cg_doc_load(&d, ctr, buf, sizeof buf, err, sizeof err) == 0 && cg_doc_compile(buf, &c));
	CHECK(cg_log_load(&l, log, NULL, NULL, err, sizeof err) == 0);
	CHECK(cg_sim_run(&s, c.blob, &l, def, err, sizeof err) == 0);
	CHECK(s.nrows == 5);
	if (s.nrows == 5) {
		CHECK(s.rows[0].flags == CG_SIM_CHANGED && s.rows[0].has_in && s.rows[0].out.data[0] == 9 && s.rows[0].out.bus == 1);
		CHECK(s.rows[1].flags == CG_SIM_DROPPED && !s.rows[1].has_out);
		CHECK(s.rows[2].flags == CG_SIM_UNCHANGED);
		CHECK(s.rows[3].flags == CG_SIM_GENERATED && !s.rows[3].has_in && s.rows[3].t_us == 1010000);
		CHECK(s.rows[4].flags == CG_SIM_UNCHANGED); /* the rule writes the value already there */
	}
	CHECK(s.n_in == 4 && s.n_out == 4 && s.passed == 1 && s.ruled == 2 && s.dropped == 1 && s.generated == 1);
	cg_sim_free(&s);
	cg_log_free(&l);

	/* a day-long gap is cut off, not simulated */
	t_write(log, "(1.000000) can0 004#00\n(90000.000000) can0 004#00\n");
	CHECK(cg_log_load(&l, log, NULL, NULL, err, sizeof err) == 0);
	CHECK(cg_sim_run(&s, c.blob, &l, def, err, sizeof err) == 0 && s.truncated && s.n_in == 1);
	cg_sim_free(&s);
	cg_log_free(&l);
	memset(&l, 0, sizeof l);
	CHECK(cg_sim_run(&s, c.blob, &l, def, err, sizeof err) == -1 && *err);
	t_rmdir();
	return t_done("test_sim");
}
