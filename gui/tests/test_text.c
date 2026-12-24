/* cg_text: editor positions, the send and voltage fields, the Markdown the
 * Help page shows. */
#include "cg_text.h"
#include "test.h"

static cg_md_block md[64];

int main(void)
{
	const char *s = "ab\n\xc2\xb5\x63\n\nz";
	int line, col;
	CHECK(cg_utf_count(s, strlen(s)) == 8);
	CHECK(cg_utf_offset(s, 4) == 5);
	CHECK(cg_utf_offset(s, 99) == strlen(s));
	cg_line_col(s, 0, &line, &col);
	CHECK(line == 1 && col == 1);
	cg_line_col(s, 4, &line, &col);
	CHECK(line == 2 && col == 2);
	cg_line_col(s, 8, &line, &col);
	CHECK(line == 4 && col == 2);
	CHECK(cg_line_begin(s, 5) == 3 && cg_line_end(s, 5) == 6);

	char cr[] = "a\r\nb\r\n";
	CHECK(cg_strip_cr(cr) == 2 && !strcmp(cr, "a\nb\n"));

	ctr_frame f;
	CHECK(!cg_parse_frame(1, " 0x123 ", 0, "11 22aA", &f));
	CHECK(f.bus == 1 && f.id == 0x123 && f.dlc == 3 && f.data[2] == 0xAA && !f.flags);
	CHECK(!cg_parse_frame(0, "18FEF100", 1, "", &f) && f.id == 0x18FEF100 && f.dlc == 0);
	CHECK(cg_parse_frame(0, "", 0, "", &f));
	CHECK(cg_parse_frame(0, "800", 0, "", &f));
	CHECK(cg_parse_frame(0, "20000000", 1, "", &f));
	CHECK(cg_parse_frame(0, "123456789AB", 1, "", &f));
	CHECK(cg_parse_frame(0, "12G", 0, "", &f));
	CHECK(cg_parse_frame(0, "1", 0, "1", &f));
	CHECK(cg_parse_frame(0, "1", 0, "xx", &f));
	CHECK(cg_parse_frame(0, "1", 0, "112233445566778899", &f));

	int32_t mv;
	CHECK(!cg_parse_volts("13.8", &mv) && mv == 13800);
	CHECK(!cg_parse_volts(" 0 V", &mv) && mv == 0);
	CHECK(cg_parse_volts("", &mv) && cg_parse_volts("41", &mv) &&
	      cg_parse_volts("-1", &mv) && cg_parse_volts("5x", &mv));

	int n = cg_md_parse("# T\n\nOne `two`\n**three**\n\n- item\n  more\n```\na | b `c`\n\n```\n"
	                    "| h | i |\n|---|---|\n| 1 | 2 |\n## S\n", md, 64);
	CHECK(n == 8);
	CHECK(md[0].kind == CG_MD_H1 && !strcmp(md[0].text, "T"));
	CHECK(md[1].kind == CG_MD_PARA && !strcmp(md[1].text, "One two three"));
	CHECK(md[2].kind == CG_MD_ITEM && !strcmp(md[2].text, "item more"));
	CHECK(md[3].kind == CG_MD_CODE && !strcmp(md[3].text, "a | b `c`"));
	CHECK(md[4].kind == CG_MD_CODE && !md[4].text[0]);
	CHECK(md[5].kind == CG_MD_ROW && !strcmp(md[5].text, "h\ti"));
	CHECK(md[6].kind == CG_MD_ROW && !strcmp(md[6].text, "1\t2"));
	CHECK(md[7].kind == CG_MD_H2);
	CHECK(cg_md_parse("a\n\nb\n\nc\n", md, 2) == 2);

	printf("test_text: %d checks, %d failed\n", t_count, t_fail);
	return t_fail != 0;
}
