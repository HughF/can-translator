/* A check macro and a scratch directory for the back-end tests. */
#ifndef TEST_H
#define TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int t_fail, t_count;

#define CHECK(x) \
	do { \
		t_count++; \
		if (!(x)) { t_fail++; printf("FAIL  %s:%d: %s\n", __FILE__, __LINE__, #x); fflush(stdout); } \
	} while (0)

static char t_dir[64];

static inline void t_tmp(void)
{
	strcpy(t_dir, "/tmp/cg_test.XXXXXX");
	if (!mkdtemp(t_dir)) { perror("mkdtemp"); exit(1); }
}

static inline const char *t_path(const char *name)
{
	static char p[8][256];
	static int i;
	i = (i + 1) % 8;
	snprintf(p[i], sizeof p[i], "%s/%s", t_dir, name);
	return p[i];
}

static inline void t_write(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	if (!f || fputs(text, f) < 0 || fclose(f)) { perror(path); exit(1); }
}

static inline void t_rmdir(void)
{
	char cmd[96];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", t_dir);
	if (system(cmd)) printf("could not remove %s\n", t_dir);
}

static inline int t_done(const char *name)
{
	printf("%s  %s: %d checks, %d failed\n", t_fail ? "FAIL" : "ok  ", name, t_count, t_fail);
	return t_fail ? 1 : 0;
}

#endif
