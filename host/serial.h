#ifndef SERIAL_H
#define SERIAL_H

#include <stdint.h>

typedef struct serial serial;

serial *serial_open(const char *path);
int serial_write(serial *s, const uint8_t *p, int len);                /* len, or -1 (also after 1 s stuck) */
int serial_read(serial *s, uint8_t *p, int max, int timeout_ms);       /* bytes, 0 on timeout, -1 on error */
void serial_close(serial *s);
const char *serial_find(void);                                         /* NULL when nothing is found */
uint32_t serial_ms(void);                                              /* monotonic clock, wraps */

#endif
