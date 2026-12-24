/* cantr-simdev: a fake CAN translator on a pseudo-terminal.
 *
 * Runs the same core (rule interpreter, storage, USB protocol) as the firmware, so the
 * PC tool can be tested without hardware. CAN traffic comes from stdin and goes to
 * stdout, both in candump -L notation without the time: "can0 123#1122".
 *
 * usage: cantr-simdev [--store FILE] [--link PATH]
 *   --store FILE   keep the configuration in FILE between runs
 *   --link PATH    make PATH a symlink to the pseudo-terminal (default: print its name) */
#define _XOPEN_SOURCE 700
#include "../core/ctr_proto.h"
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define AREA 65536

static uint8_t store[AREA];
static const char *store_file;
static int pty;
static ctr_can_stats stats[2];
static int can_mode[2];
static uint32_t can_rate[2];

static uint32_t now_ms(void)
{
	static struct timespec t0;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	if (!t0.tv_sec) t0 = t;
	return (uint32_t)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
}

static void save(void)
{
	if (!store_file) return;
	FILE *f = fopen(store_file, "wb");
	if (f) { fwrite(store, 1, AREA, f); fclose(f); }
}

static int h_erase(void *c) { (void)c; memset(store, 0xFF, AREA); save(); return 0; }
static int h_write(void *c, uint32_t off, const uint8_t *page)
{
	(void)c;
	if (off % CTR_PAGE || off + CTR_PAGE > AREA) return -1;
	for (int i = 0; i < CTR_PAGE; i++) store[off + i] &= page[i]; /* flash can only clear bits */
	save();
	return 0;
}
static int h_usb(void *c, const uint8_t *p, int len)
{
	(void)c;
	return write(pty, p, (size_t)len) == len;
}
static void h_config(void *c, int bus, uint32_t rate, int mode)
{
	(void)c;
	can_mode[bus] = mode;
	can_rate[bus] = rate;
	fprintf(stderr, "simdev: bus %c %s", 'a' + bus, mode == CTR_CAN_OFF ? "off" : mode == CTR_CAN_LISTEN ? "listen only" : "normal");
	if (mode != CTR_CAN_OFF) fprintf(stderr, " at %u bit/s", rate);
	fputc('\n', stderr);
}
static int h_tx(void *c, const ctr_frame *f)
{
	(void)c;
	printf((f->flags & CTR_FF_EXT) ? "can%d %08X#" : "can%d %03X#", f->bus, f->id);
	if (f->flags & CTR_FF_RTR) putchar('R');
	else for (int i = 0; i < f->dlc; i++) printf("%02X", f->data[i]);
	putchar('\n');
	fflush(stdout);
	stats[f->bus].tx++;
	return 0;
}
static void h_stats(void *c, int bus, ctr_can_stats *s) { (void)c; *s = stats[bus]; }
static void h_out(void *c, int n, int on) { (void)c; printf("out%d %s\n", n + 1, on ? "on" : "off"); fflush(stdout); }
static int32_t h_in(void *c, int n) { (void)c; return n == 2 ? 13800 : 0; }
static void h_reboot(void *c) { (void)c; fprintf(stderr, "simdev: reboot\n"); exit(0); }

static int parse_line(const char *s, ctr_frame *f)
{
	unsigned bus, id;
	char data[32] = "";
	int idlen = 0;
	if (sscanf(s, " can%u %x%n#%31s", &bus, &id, &idlen, data) < 2 || bus > 1) return -1;
	const char *h = strchr(s, '#');
	if (!h) return -1;
	const char *idstart = h;
	while (idstart > s && idstart[-1] != ' ') idstart--;
	memset(f, 0, sizeof *f);
	f->bus = (uint8_t)bus;
	f->id = id;
	if (h - idstart > 3) f->flags |= CTR_FF_EXT;
	if (data[0] == 'R') { f->flags |= CTR_FF_RTR; return 0; }
	for (const char *p = data; p[0] && p[1] && f->dlc < 8; p += 2) {
		char b[3] = {p[0], p[1], 0};
		f->data[f->dlc++] = (uint8_t)strtoul(b, NULL, 16);
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *link = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--store") && i + 1 < argc) store_file = argv[++i];
		else if (!strcmp(argv[i], "--link") && i + 1 < argc) link = argv[++i];
		else { fprintf(stderr, "usage: cantr-simdev [--store FILE] [--link PATH]\n"); return 2; }
	}
	memset(store, 0xFF, AREA);
	if (store_file) {
		FILE *f = fopen(store_file, "rb");
		if (f) { if (fread(store, 1, AREA, f) != AREA) memset(store, 0xFF, AREA); fclose(f); }
	}

	pty = posix_openpt(O_RDWR | O_NOCTTY);
	if (pty < 0 || grantpt(pty) || unlockpt(pty)) { perror("pty"); return 1; }
	struct termios t;
	tcgetattr(pty, &t);
	cfmakeraw(&t);
	tcsetattr(pty, TCSANOW, &t);
	const char *name = ptsname(pty);
	if (link) {
		unlink(link);
		if (symlink(name, link)) { perror(link); return 1; }
	}
	fprintf(stderr, "simdev: port %s\n", link ? link : name);

	static ctr_app app;
	ctr_app_hal hal = {NULL, store, AREA, h_erase, h_write, h_usb, h_config, h_tx, h_stats, h_out, h_in, h_reboot};
	ctr_app_init(&app, &hal, now_ms());

	char line[128];
	unsigned ll = 0;
	int stdin_open = 1;
	for (;;) {
		struct pollfd pf[2] = {{pty, POLLIN, 0}, {stdin_open ? 0 : -1, POLLIN, 0}};
		poll(pf, 2, 1);
		if (pf[0].revents & POLLIN) {
			uint8_t buf[512];
			ssize_t n = read(pty, buf, sizeof buf);
			if (n > 0) ctr_app_usb_rx(&app, buf, (int)n);
		}
		if (pf[1].revents & (POLLIN | POLLHUP)) {
			char c;
			ssize_t n = read(0, &c, 1);
			if (n <= 0) stdin_open = 0;
			else if (c != '\n') { if (ll < sizeof line - 1) line[ll++] = c; }
			else {
				ctr_frame f;
				line[ll] = 0;
				ll = 0;
				if (!strcmp(line, "quit")) break;
				if (parse_line(line, &f) == 0 && can_mode[f.bus] != CTR_CAN_OFF) {
					stats[f.bus].rx++;
					ctr_app_can_rx(&app, &f, now_ms());
				}
			}
		}
		ctr_app_poll(&app, now_ms());
	}
	if (link) unlink(link);
	return 0;
}
