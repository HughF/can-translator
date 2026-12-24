#ifndef CANTR_H
#define CANTR_H

#include "ctr_compile.h"
#include "ctr_simrun.h" /* parse_frame_text, format_frame_text */

char *read_file(const char *path, long *len);
ctr_compiled *compile_file(const char *path, char **src_out, long *src_len);

int cmd_sim(int argc, char **argv);
int cmd_link(const char *cmd, int argc, char **argv); /* commands that talk to a module */

#endif
