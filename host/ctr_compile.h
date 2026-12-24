#ifndef CTR_COMPILE_H
#define CTR_COMPILE_H

#include "../core/ctr.h"

typedef struct {
	uint8_t blob[CTR_MAX_BLOB];
	uint32_t len;
	int nvars, nrules;
	char var_name[CTR_MAX_VARS][32];
	char rule_name[CTR_MAX_RULES][32]; /* "" when the rule has no name */
	int rule_line[CTR_MAX_RULES];
	char err[256]; /* "line N: message" on failure */
} ctr_compiled;

/* Compiles rule-language text. Returns 0 on success. The result has passed ctr_verify(). */
int ctr_compile(const char *src, ctr_compiled *out);

#endif
