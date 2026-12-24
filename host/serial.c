/* Serial port access for cantr. POSIX is tested; the Windows half compiles from the
 * documented Win32 calls but has not been run. */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE /* cfmakeraw */
#endif
#include "serial.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

struct serial { HANDLE h; };

#define WRITE_MS 1000

serial *serial_open(const char *path)
{
	char name[64];
	snprintf(name, sizeof name, "%s%s", strncmp(path, "\\\\.\\", 4) ? "\\\\.\\" : "", path);
	HANDLE h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return NULL;
	COMMTIMEOUTS to = {MAXDWORD, MAXDWORD, 1, 0, WRITE_MS};
	SetCommTimeouts(h, &to);
	DCB dcb = {.DCBlength = sizeof dcb};
	GetCommState(h, &dcb);
	dcb.BaudRate = 115200; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
	dcb.fDtrControl = DTR_CONTROL_ENABLE; dcb.fRtsControl = RTS_CONTROL_ENABLE;
	dcb.fOutX = dcb.fInX = FALSE; dcb.fBinary = TRUE;
	SetCommState(h, &dcb);
	serial *s = malloc(sizeof *s);
	if (!s) { CloseHandle(h); return NULL; }
	s->h = h;
	return s;
}

int serial_write(serial *s, const uint8_t *p, int len)
{
	DWORD n;
	return WriteFile(s->h, p, (DWORD)len, &n, NULL) && (int)n == len ? len : -1;
}

int serial_read(serial *s, uint8_t *p, int max, int timeout_ms)
{
	COMMTIMEOUTS t = {MAXDWORD, MAXDWORD, (DWORD)(timeout_ms > 0 ? timeout_ms : 1), 0, WRITE_MS};
	DWORD n;
	SetCommTimeouts(s->h, &t);
	return ReadFile(s->h, p, (DWORD)max, &n, NULL) ? (int)n : -1;
}

void serial_close(serial *s) { CloseHandle(s->h); free(s); }

const char *serial_find(void) { return NULL; }

uint32_t serial_ms(void) { return (uint32_t)GetTickCount64(); }

#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/select.h> /* macOS documents poll() as not working on devices */
#endif

struct serial { int fd, empty; };

serial *serial_open(const char *path)
{
	/* non-blocking: neither open() nor a module that stops reading may hang the caller */
	int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (fd < 0) return NULL;
	struct termios t;
	if (tcgetattr(fd, &t) == 0) {
		cfmakeraw(&t);
		t.c_cflag |= CLOCAL | CREAD;
		t.c_cc[VMIN] = 0;
		t.c_cc[VTIME] = 0;
		tcsetattr(fd, TCSANOW, &t);
	}
	tcflush(fd, TCIOFLUSH);
	serial *s = malloc(sizeof *s);
	if (!s) { close(fd); return NULL; }
	s->fd = fd;
	s->empty = 0;
	return s;
}

/* 1 ready, 0 timeout, -1 error. */
static int wait_fd(int fd, int writing, int timeout_ms)
{
#ifdef __APPLE__
	fd_set set;
	struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
	if (fd >= FD_SETSIZE) return -1;
	FD_ZERO(&set);
	FD_SET(fd, &set);
	int r = select(fd + 1, writing ? NULL : &set, writing ? &set : NULL, NULL, &tv);
	if (r < 0) return errno == EINTR ? 0 : -1;
	return r > 0;
#else
	struct pollfd pf = {fd, (short)(writing ? POLLOUT : POLLIN), 0};
	int r = poll(&pf, 1, timeout_ms);
	if (r < 0) return errno == EINTR ? 0 : -1;
	if (r == 0) return 0;
	return (pf.revents & (POLLERR | POLLNVAL)) ? -1 : 1;
#endif
}

int serial_write(serial *s, const uint8_t *p, int len)
{
	int done = 0;
	while (done < len) {
		ssize_t n = write(s->fd, p + done, (size_t)(len - done));
		if (n < 0) {
			if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return -1;
			if (wait_fd(s->fd, 1, 1000) <= 0) return -1;
			continue;
		}
		done += (int)n;
	}
	return len;
}

int serial_read(serial *s, uint8_t *p, int max, int timeout_ms)
{
	int r = wait_fd(s->fd, 0, timeout_ms);
	if (r <= 0) return r;
	ssize_t n = read(s->fd, p, (size_t)max);
	if (n > 0) { s->empty = 0; return (int)n; }
	if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
	/* readable with nothing to read, again and again: the other end has gone */
	return ++s->empty >= 3 ? -1 : 0;
}

void serial_close(serial *s) { close(s->fd); free(s); }

/* Linux names USB serial ports by product string. On macOS the first usbmodem is taken. */
const char *serial_find(void)
{
	static char path[512];
	static const struct { const char *dir, *match, *prefix; } places[] = {
		{"/dev/serial/by-id", "CAN_Translator", ""},
		{"/dev", "cu.usbmodem", ""},
	};
	for (unsigned i = 0; i < sizeof places / sizeof places[0]; i++) {
		DIR *d = opendir(places[i].dir);
		if (!d) continue;
		struct dirent *e;
		while ((e = readdir(d))) {
			if (!strstr(e->d_name, places[i].match)) continue;
			snprintf(path, sizeof path, "%s/%s", places[i].dir, e->d_name);
			closedir(d);
			return path;
		}
		closedir(d);
	}
	return NULL;
}

uint32_t serial_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}
#endif
