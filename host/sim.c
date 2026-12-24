/* Offline simulation: feeds a candump -L log through the same interpreter the module runs.
 * The log parsing and time stepping are in ctr_simrun.c, shared with the GUI. */
#include "cantr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const char *iface[2];
	ctr_simrun run;
	unsigned long n_out;
} simctx;

static void print_frame(simctx *s, const ctr_frame *f, const char *mark)
{
	char txt[40];
	long long us = ctr_simrun_us(&s->run);
	format_frame_text(f, txt);
	printf("%s(%lld.%06lld) %s %s\n", mark, us / 1000000, us % 1000000, s->iface[f->bus], txt);
}

static void sim_tx(void *ctx, uint32_t now_ms, const ctr_frame *f)
{
	simctx *s = ctx;
	(void)now_ms;
	s->n_out++;
	print_frame(s, f, "");
}

static void sim_out(void *ctx, uint32_t now_ms, int n, int on)
{
	simctx *s = ctx;
	(void)now_ms;
	long long us = ctr_simrun_us(&s->run);
	printf("(%lld.%06lld) out%d %s\n", us / 1000000, us % 1000000, n + 1, on ? "on" : "off");
}

int cmd_sim(int argc, char **argv)
{
	const char *iface[2] = {"can0", "can1"};
	int32_t in[CTR_NIN] = {0, 0, 13800};
	int all = 0;
	if (argc < 2) return -1;
	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--all")) all = 1;
		else if (i + 1 >= argc) return -1;
		else if (!strcmp(argv[i], "--a")) iface[0] = argv[++i];
		else if (!strcmp(argv[i], "--b")) iface[1] = argv[++i];
		else if (!strcmp(argv[i], "--in1")) in[0] = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--in2")) in[1] = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--vin")) in[2] = atoi(argv[++i]);
		else return -1;
	}
	ctr_compiled *cc = compile_file(argv[0], NULL, NULL);
	if (!cc) return 1;
	FILE *f = fopen(argv[1], "r");
	if (!f) { fprintf(stderr, "cantr: cannot open %s\n", argv[1]); return 1; }

	simctx *s = calloc(1, sizeof *s);
	s->iface[0] = iface[0];
	s->iface[1] = iface[1];
	ctr_simrun_cb cb = {sim_tx, sim_out, s};
	ctr_simrun_init(&s->run, cc->blob, in, &cb);
	char line[CTR_LOG_LINE];
	int lineno = 0;
	unsigned long n_in = 0, n_skipped = 0;

	while (fgets(line, sizeof line, f)) {
		long long t;
		char name[32];
		ctr_frame fr;
		lineno++;
		int k = ctr_log_parse_line(line, &t, name, &fr);
		if (k == CTR_LOG_SKIP) continue;
		if (k == CTR_LOG_BAD) {
			fprintf(stderr, "%s:%d: not a classic CAN candump -L line, skipped\n", argv[1], lineno);
			n_skipped++;
			continue;
		}
		if (!strcmp(name, s->iface[0])) fr.bus = 0;
		else if (!strcmp(name, s->iface[1])) fr.bus = 1;
		else { n_skipped++; continue; }

		ctr_simrun_to(&s->run, t);
		if (all) print_frame(s, &fr, "< ");
		n_in++;
		ctr_simrun_rx(&s->run, &fr);
	}
	fclose(f);
	if (!s->run.started) { fprintf(stderr, "cantr: no frames for %s or %s in the log (see --a, --b)\n", iface[0], iface[1]); return 1; }
	const ctr_engine *e = &s->run.eng;
	fprintf(stderr,
	        "%lu frames in, %lu out: %u passed unchanged, %u through a rule, %u dropped, %u generated",
	        n_in, s->n_out, e->n_fwd, e->n_rewritten, e->n_drop, e->n_generated);
	if (n_skipped) fprintf(stderr, "; %lu log lines skipped", n_skipped);
	fputc('\n', stderr);
	free(s);
	free(cc);
	return 0;
}
