#include "cg_doc.h"
#include "test.h"
#include <sys/stat.h>

static char buf[CG_DOC_MAX], other[CG_DOC_MAX];
static cg_compiled c;

int main(int argc, char **argv)
{
	cg_doc d;
	char err[CG_ERR_MAX];
	CHECK(argc == 2);
	t_tmp();

	cg_doc_new(&d, buf, sizeof buf);
	CHECK(!d.modified && !d.path[0]);
	CHECK(cg_doc_compile(buf, &c) && c.ok && c.nrules == 0 && c.bitrate[0] == 500000 && c.bitrate[1] == 500000);
	CHECK(cg_doc_disk_changed(&d) == 0);
	CHECK(cg_doc_save(&d, NULL, buf, err, sizeof err) == -1);

	/* every snippet alone in a minimal file, and all of them together */
	const char *base = "bus a 500000\nbus b 500000\n";
	for (int i = 0; i < CG_SNIP_COUNT; i++) {
		strcpy(buf, base);
		CHECK(cg_doc_insert(buf, sizeof buf, strlen(buf), cg_doc_snippet(i)) == (long)strlen(buf));
		if (!cg_doc_compile(buf, &c)) printf("snippet %s: %s\n", cg_doc_snippet_title(i), c.error);
		CHECK(c.ok);
		CHECK(*cg_doc_snippet_title(i));
	}
	strcpy(buf, base);
	for (int i = 0; i < CG_SNIP_COUNT; i++) cg_doc_insert(buf, sizeof buf, strlen(buf), cg_doc_snippet(i));
	CHECK(cg_doc_compile(buf, &c) && c.nrules == 7 && c.nvars == 1 && !strcmp(c.var_name[0], "counter"));

	char sk[64];
	strcpy(buf, base);
	cg_doc_insert(buf, sizeof buf, strlen(buf), cg_doc_rule_skeleton(0, 0x280, 0, sk, sizeof sk));
	cg_doc_insert(buf, sizeof buf, strlen(buf), cg_doc_rule_skeleton(1, 0x18FEF100, 1, sk, sizeof sk));
	CHECK(cg_doc_compile(buf, &c) && c.nrules == 2);
	CHECK(c.rules[1].ext && c.rules[1].bus == 1 && c.rules[1].id == 0x18FEF100);

	/* errors carry the line */
	CHECK(!cg_doc_compile("bus a 500000\n\non a 0x100\n    nonsense = 1\n", &c));
	CHECK(c.error_line == 4 && !strncmp(c.error, "line 4: ", 8) && c.error_msg == c.error + 8);
	CHECK(cg_doc_match_rule(&c, 0, 0x100, 0) == -1);

	/* rule facts and matching */
	CHECK(cg_doc_compile("bus a 500000\nbus b 125000 listen\nvar x = 3\n"
	                     "on a 0x105 as first\n on a 0x100 mask 0x7F0\n on b 0x100\n every 20 ms send a 0x99\n", &c));
	CHECK(c.nrules == 4 && c.nvars == 1 && c.listen_only[1] && !c.listen_only[0] && c.bitrate[1] == 125000);
	CHECK(!strcmp(c.rules[0].name, "first") && c.rules[0].line == 4 && c.rules[3].timer && c.rules[3].period_ms == 20);
	CHECK(cg_doc_match_rule(&c, 0, 0x105, 0) == 0);
	CHECK(cg_doc_match_rule(&c, 0, 0x10F, 0) == 1);
	CHECK(cg_doc_match_rule(&c, 1, 0x100, 0) == 2);
	CHECK(cg_doc_match_rule(&c, 0, 0x99, 0) == -1); /* a timer is not a match */
	CHECK(cg_doc_match_rule(&c, 0, 0x105, 1) == -1);
	CHECK(c.blob_len > 0 && c.blob_len <= c.blob_limit && c.blob_crc == ctr_rd32(c.blob + 12));

	/* files */
	const char *p = t_path("a.ctr");
	t_write(p, "\xEF\xBB\xBF" "bus a 500000\r\n# x\r\n");
	CHECK(cg_doc_load(&d, p, buf, sizeof buf, err, sizeof err) == 0);
	CHECK(!strcmp(buf, "bus a 500000\n# x\n") && !d.modified && !strcmp(d.path, p));
	CHECK(cg_doc_disk_changed(&d) == 0);
	strcat(buf, "bus b 500000\n");
	cg_doc_edited(&d, buf);
	CHECK(d.modified);
	buf[strlen(buf) - strlen("bus b 500000\n")] = 0;
	cg_doc_edited(&d, buf);
	CHECK(!d.modified);
	CHECK(cg_doc_save(&d, NULL, buf, err, sizeof err) == 0 && cg_doc_disk_changed(&d) == 0);
	FILE *f = fopen(p, "rb");
	size_t n = fread(other, 1, sizeof other, f);
	fclose(f);
	other[n] = 0;
	CHECK(!strcmp(other, "\xEF\xBB\xBF" "bus a 500000\r\n# x\r\n")); /* line ends and BOM kept */

	t_write(p, "bus a 250000\n# changed elsewhere\n");
	CHECK(cg_doc_disk_changed(&d) == 1);
	cg_doc_disk_ack(&d);
	CHECK(cg_doc_disk_changed(&d) == 0 && d.modified);
	cg_doc_edited(&d, buf);
	CHECK(d.modified);
	CHECK(cg_doc_load(&d, d.path, buf, sizeof buf, err, sizeof err) == 0 && strstr(buf, "elsewhere"));
	unlink(p);
	CHECK(cg_doc_disk_changed(&d) == -1);

	/* failures leave everything alone */
	strcpy(other, buf);
	CHECK(cg_doc_load(&d, t_path("none"), buf, sizeof buf, err, sizeof err) == -1 && *err);
	CHECK(cg_doc_load(&d, t_dir, buf, sizeof buf, err, sizeof err) == -1);
	f = fopen(p, "wb");
	fwrite("a\0b", 1, 3, f);
	fclose(f);
	CHECK(cg_doc_load(&d, p, buf, sizeof buf, err, sizeof err) == -1 && strstr(err, "not a text file"));
	f = fopen(p, "wb");
	for (int i = 0; i < CG_DOC_MAX + 10; i++) fputc('#', f);
	fclose(f);
	CHECK(cg_doc_load(&d, p, buf, sizeof buf, err, sizeof err) == -1 && strstr(err, "too large"));
	CHECK(!strcmp(buf, other));
	CHECK(cg_doc_save(&d, t_path("no/such/dir"), buf, err, sizeof err) == -1 && *err);

	/* editing helpers */
	strcpy(buf, "one\ntwo");
	CHECK(cg_doc_insert(buf, sizeof buf, 5, "X\n") == 6 && !strcmp(buf, "one\nX\ntwo"));
	strcpy(buf, "one");
	CHECK(cg_doc_insert(buf, sizeof buf, 99, "X\n") == 6 && !strcmp(buf, "one\nX\n"));
	strcpy(buf, "abc\n");
	CHECK(cg_doc_insert(buf, 6, 0, "XY\n") == -1 && !strcmp(buf, "abc\n"));
	size_t chars;
	CHECK(cg_doc_line_offset("\xC3\xA9\nb\nc", 3, &chars) == 5 && chars == 4);
	CHECK(cg_doc_line_offset("a\nb", 9, NULL) == 3);

	/* the examples compile */
	char path[1024];
	const char *ex[] = {"citm02_vehicle_type", "gearbox_swap", "language_tour"};
	for (int i = 0; i < 3; i++) {
		snprintf(path, sizeof path, "%s/examples/%s.ctr", argv[1], ex[i]);
		CHECK(cg_doc_load(&d, path, buf, sizeof buf, err, sizeof err) == 0 && cg_doc_compile(buf, &c));
	}
	t_rmdir();
	return t_done("test_doc");
}
