#include "cg_ports.h"
#include "test.h"
#include <sys/stat.h>

int main(void)
{
	cg_port p[16];
	t_tmp();
	CHECK(cg_ports_scan(t_path("nothing"), p, 16) == 0);
#ifndef __APPLE__
	mkdir(t_path("serial"), 0700);
	mkdir(t_path("serial/by-id"), 0700);
	const char *tty[] = {"ttyACM0", "ttyACM2", "ttyACM10", "ttyUSB0", "ttyS0", "other"};
	for (int i = 0; i < 6; i++) t_write(t_path(tty[i]), "");
	CHECK(!symlink("../../ttyACM10", t_path("serial/by-id/usb-HF_CAN_Translator_123-if00")));
	CHECK(!symlink("../../ttyUSB0", t_path("serial/by-id/usb-FTDI_adapter-if00")));
	CHECK(!symlink("../../gone", t_path("serial/by-id/usb-dangling")));

	int n = cg_ports_scan(t_dir, p, 16);
	CHECK(n == 4); /* ttyS0 and "other" are not listed, linked ones once */
	CHECK(p[0].is_module && strstr(p[0].path, "/ttyACM10") && !strstr(p[0].path, "by-id"));
	CHECK(!strcmp(p[0].label, "usb-HF_CAN_Translator_123-if00"));
	CHECK(strstr(p[1].path, "/ttyACM0") && !p[1].is_module && !strcmp(p[1].label, "ttyACM0"));
	CHECK(strstr(p[2].path, "/ttyACM2"));
	CHECK(strstr(p[3].path, "/ttyUSB0") && !strcmp(p[3].label, "usb-FTDI_adapter-if00"));
	CHECK(cg_ports_scan(t_dir, p, 2) == 2);
#endif
	int real = cg_ports_list(p, 16);
	CHECK(real >= 0 && real <= 16);
	for (int i = 0; i < real; i++) printf("      port here: %s (%s)%s\n", p[i].path, p[i].label, p[i].is_module ? " module" : "");
	t_rmdir();
	return t_done("test_ports");
}
