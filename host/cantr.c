/* cantr: PC tool for the CAN translator. */
#include "cantr.h"
#include "../core/ctr_proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *read_file(const char *path, long *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) { fprintf(stderr, "cantr: cannot open %s\n", path); return NULL; }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *s = malloc((size_t)n + 1);
	if (!s || fread(s, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(s); return NULL; }
	fclose(f);
	s[n] = 0;
	if (len) *len = n;
	return s;
}

ctr_compiled *compile_file(const char *path, char **src_out, long *src_len)
{
	char *src = read_file(path, src_len);
	if (!src) return NULL;
	ctr_compiled *cc = malloc(sizeof *cc);
	if (ctr_compile(src, cc)) {
		fprintf(stderr, "%s: %s\n", path, cc->err);
		free(cc);
		free(src);
		return NULL;
	}
	if (src_out) *src_out = src; else free(src);
	return cc;
}

static int cmd_check(int argc, char **argv)
{
	const char *out = NULL;
	if (argc < 1) return -1;
	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
		else return -1;
	ctr_compiled *cc = compile_file(argv[0], NULL, NULL);
	if (!cc) return 1;
	int nrx = 0, ntm = 0;
	const uint8_t *rules = cc->blob + CTR_HDR_LEN + 4 * cc->nvars;
	for (int i = 0; i < cc->nrules; i++)
		(rules[CTR_RULE_LEN * i] == CTR_RULE_RX) ? nrx++ : ntm++;
	printf("%s: ok. %u bytes of %u, %d receive rules, %d timed messages, %d variables\n",
	       argv[0], cc->len, CTR_MAX_BLOB, nrx, ntm, cc->nvars);
	for (int b = 0; b < 2; b++) {
		uint32_t br = ctr_bitrate(cc->blob, b);
		if (br) {
			uint32_t btr;
			int err = ctr_can_timing(CTR_CAN_CLOCK, br, &btr);
			printf("  bus %c: %u bit/s%s, unmatched frames %s\n", 'a' + b, br,
			       ctr_listen_only(cc->blob, b) ? ", listen only" : "",
			       cc->blob[26 + b] ? "pass" : "drop");
			if (err < 0 || err > 50)
				printf("  WARNING: the module cannot produce %u bit/s closely enough (error %d.%02d %%); it will keep bus %c off\n",
				       br, err < 0 ? 100 : err / 100, err < 0 ? 0 : err % 100, 'a' + b);
		}
		else printf("  bus %c: not used\n", 'a' + b);
	}
	if (out) {
		FILE *f = fopen(out, "wb");
		if (!f || fwrite(cc->blob, 1, cc->len, f) != cc->len) {
			fprintf(stderr, "cantr: cannot write %s\n", out);
			return 1;
		}
		fclose(f);
	}
	free(cc);
	return 0;
}

static void usage(void)
{
	fputs(
	    "usage: cantr COMMAND ...\n"
	    "  check FILE [-o BLOB]            compile a rule file and report\n"
	    "  sim FILE LOG [options]          run a candump -L log through the rules on the PC\n"
	    "        --a IFACE --b IFACE       log interface names for bus a and b (can0, can1)\n"
	    "        --in1 MV --in2 MV --vin MV   input voltages in millivolts\n"
	    "        --all                     also print the input frames, marked '<'\n"
	    "  upload FILE [-p PORT]           compile, send to the module, store and start\n"
	    "  download [-o FILE] [-p PORT]    read back the rule file stored in the module\n"
	    "  status [-p PORT]                module state and counters\n"
	    "  monitor [options] [-p PORT]     show the frames received on both buses\n"
	    "        --ids                     instead print a table of IDs per bus when stopped\n"
	    "        --tx                      also show the frames the module sends, marked T\n"
	    "        -t SECONDS                stop after this long (default: until Ctrl-C)\n"
	    "  vars FILE [-p PORT]             show the live values of the variables in FILE\n"
	    "  send BUS ID#DATA [-p PORT]      transmit one frame (candump notation)\n"
	    "  erase [-p PORT]                 remove the stored configuration\n"
	    "PORT defaults to $CANTR_PORT, then the first CAN translator found.\n",
	    stderr);
}

int main(int argc, char **argv)
{
	int r = -1;
	if (argc < 2) { usage(); return 2; }
	const char *c = argv[1];
	if (!strcmp(c, "check")) r = cmd_check(argc - 2, argv + 2);
	else if (!strcmp(c, "sim")) r = cmd_sim(argc - 2, argv + 2);
	else r = cmd_link(c, argc - 2, argv + 2);
	if (r < 0) { usage(); return 2; }
	return r;
}
