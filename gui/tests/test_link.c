/* cg_link against cantr-simdev: the firmware core on a pseudo-terminal. Only the
 * processes started here are ever signalled, by the pid fork() returned. */
#include "cg_doc.h"
#include "cg_link.h"
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include "test.h"
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>

static char buf[CG_DOC_MAX];
static cg_compiled c, c2;
static const char *root;

typedef struct {
	pid_t pid;
	int in; /* simdev's stdin */
	char out[256], log[256], store[256], link[256];
} simdev;

static void start_dev(simdev *d)
{
	char exe[1024];
	int fd[2];
	snprintf(exe, sizeof exe, "%s/host/cantr-simdev", root);
	strcpy(d->out, t_path("can"));
	strcpy(d->log, t_path("log"));
	strcpy(d->store, t_path("store"));
	strcpy(d->link, t_path("port"));
	unlink(d->link);
	if (pipe(fd)) { perror("pipe"); exit(1); }
	fcntl(fd[1], F_SETFD, FD_CLOEXEC);
	fflush(stdout); /* or the child writes our buffered lines out again */
	d->pid = fork();
	if (d->pid == 0) {
		dup2(fd[0], 0);
		close(fd[0]);
		if (!freopen(d->out, "a", stdout) || !freopen(d->log, "a", stderr)) _exit(126);
		execl(exe, exe, "--store", d->store, "--link", d->link, (char *)NULL);
		_exit(127);
	}
	close(fd[0]);
	d->in = fd[1];
	for (int i = 0; i < 200 && access(d->link, F_OK); i++) SDL_Delay(10);
	CHECK(!access(d->link, F_OK));
}

static void stop_dev(simdev *d, int sig)
{
	if (d->pid <= 0) return;
	kill(d->pid, sig);
	waitpid(d->pid, NULL, 0);
	close(d->in);
	d->pid = 0;
}

static void say(simdev *d, const char *line)
{
	CHECK(write(d->in, line, strlen(line)) == (ssize_t)strlen(line));
}

static int out_has(const simdev *d, const char *text)
{
	static char s[65536];
	FILE *f = fopen(d->out, "r");
	if (!f) return 0;
	size_t n = fread(s, 1, sizeof s - 1, f);
	fclose(f);
	s[n] = 0;
	return strstr(s, text) != NULL;
}

/* The next event of this type, others freed and remembered in seen. */
static unsigned seen;
static int wait_event(cg_link *l, cg_event_type type, cg_event *ev, int ms)
{
	uint64_t end = SDL_GetTicks64() + (uint64_t)ms;
	do {
		while (cg_link_next_event(l, ev)) {
			seen |= 1u << ev->type;
			if (ev->type == type) return 1;
			cg_event_free(ev);
		}
		SDL_Delay(5);
	} while (SDL_GetTicks64() < end);
	printf("no event %d within %d ms\n", (int)type, ms);
	memset(ev, 0, sizeof *ev);
	return 0;
}

static cg_snapshot snap;
#define WAIT_FOR(l, cond, ms) \
	do { \
		uint64_t end_ = SDL_GetTicks64() + (ms); \
		do { cg_link_snapshot(l, &snap); if (cond) break; SDL_Delay(5); } while (SDL_GetTicks64() < end_); \
		CHECK(cond); \
	} while (0)

static void connect_ok(cg_link *l, const char *path)
{
	cg_event ev;
	CHECK(cg_link_connect(l, path) == NULL);
	CHECK(wait_event(l, CG_EV_CONNECT, &ev, 3000) && ev.ok);
	if (!ev.ok) printf("connect: %s\n", ev.text);
}

static void op_ok(cg_link *l, cg_event_type type, cg_event *ev)
{
	CHECK(wait_event(l, type, ev, 10000));
	CHECK(ev->ok);
	if (!ev->ok) printf("op %d: %s\n", (int)type, ev->text);
}

/* A rule file of about n bytes. */
static void big_rules(char *out, size_t n, cg_compiled *cc)
{
	size_t len = (size_t)sprintf(out, "bus a 500000\nbus b 500000\n");
	while (len < n) len += (size_t)sprintf(out + len, "# padding padding padding padding padding\n");
	CHECK(cg_doc_compile(out, cc));
}

int main(int argc, char **argv)
{
	CHECK(argc == 2);
	root = argv[1];
	signal(SIGPIPE, SIG_IGN);
	t_tmp();
	simdev dev = {0};
	cg_event ev;
	char err[256], path[1024];
	cg_doc doc;

	cg_link *l = cg_link_create(0);
	CHECK(l != NULL);
	cg_link_snapshot(l, &snap);
	CHECK(snap.state == CG_DISCONNECTED && !snap.have_status);
	CHECK(cg_link_upload(l, c.blob, 100, "", 0) != NULL);
	CHECK(cg_link_download(l) != NULL && cg_link_erase(l) != NULL && cg_link_monitor(l, 1, 0) != NULL);
	CHECK(cg_link_connect(l, "") != NULL);

	/* things that are not the module */
	CHECK(cg_link_connect(l, t_path("nothing")) == NULL);
	CHECK(wait_event(l, CG_EV_CONNECT, &ev, 2000) && !ev.ok && strstr(ev.text, "cannot open"));
	t_write(t_path("file"), "precious\n");
	CHECK(cg_link_connect(l, t_path("file")) == NULL);
	CHECK(wait_event(l, CG_EV_CONNECT, &ev, 2000) && !ev.ok && strstr(ev.text, "not a serial port"));
	CHECK(cg_link_connect(l, "/dev/null") == NULL);
	CHECK(wait_event(l, CG_EV_CONNECT, &ev, 3000) && !ev.ok);
	cg_link_snapshot(l, &snap);
	CHECK(snap.state == CG_DISCONNECTED && *snap.error);

	/* connect, hello, status */
	start_dev(&dev);
	connect_ok(l, dev.link);
	cg_link_snapshot(l, &snap);
	CHECK(snap.state == CG_CONNECTED && snap.proto == 1 && !strcmp(snap.fw_version, CTR_FW_VERSION));
	CHECK(snap.area == 65536 && snap.max_blob == CTR_MAX_BLOB && !strcmp(snap.port, dev.link));
	CHECK(snap.have_status && snap.status_age_ms < 500 && !snap.st.running && !snap.st.cfg_err && !snap.have_config);
	CHECK(snap.st.in_mv[2] == 13800 && snap.st.in_mv[0] == 0 && snap.st.bus[0].mode == CTR_CAN_OFF);
	CHECK(cg_link_connect(l, dev.link) != NULL);
	uint32_t up = snap.st.uptime_ms;
	WAIT_FOR(l, snap.st.uptime_ms >= up + 500, 2000);

	CHECK(cg_link_download(l) == NULL);
	CHECK(wait_event(l, CG_EV_DOWNLOAD, &ev, 3000) && !ev.ok && strstr(ev.text, "no configuration"));

	/* upload, download, compare */
	snprintf(path, sizeof path, "%s/examples/gearbox_swap.ctr", root);
	CHECK(cg_doc_load(&doc, path, buf, sizeof buf, err, sizeof err) == 0 && cg_doc_compile(buf, &c));
	CHECK(cg_link_compare(l, c.blob, c.blob_len, buf, strlen(buf)) == NULL);
	op_ok(l, CG_EV_COMPARE, &ev);
	CHECK(ev.compare == CG_CMP_EMPTY);
	CHECK(cg_link_upload(l, c.blob, c.blob_len, buf, strlen(buf)) == NULL);
	const char *why = cg_link_download(l); /* one long operation at a time */
	CHECK(why && strstr(why, "upload"));
	CHECK(cg_link_monitor(l, 1, 0) != NULL);
	op_ok(l, CG_EV_UPLOAD, &ev);
	cg_link_snapshot(l, &snap);
	CHECK(snap.st.running && snap.have_config && snap.cfg_crc == c.blob_crc && snap.cfg_nvars == c.nvars);
	CHECK(snap.cfg_blob_len == c.blob_len && snap.cfg_text_len == strlen(buf) && snap.progress == 100);
	CHECK(snap.st.bus[0].bitrate == c.bitrate[0] && snap.st.bus[0].mode == CTR_CAN_NORMAL);
	CHECK(cg_link_download(l) == NULL);
	op_ok(l, CG_EV_DOWNLOAD, &ev);
	CHECK(ev.data && ev.data_len == strlen(buf) && !strcmp(ev.data, buf));
	cg_event_free(&ev);
	CHECK(cg_link_compare(l, c.blob, c.blob_len, buf, strlen(buf)) == NULL);
	op_ok(l, CG_EV_COMPARE, &ev);
	CHECK(ev.compare == CG_CMP_SAME);
	CHECK(cg_link_compare(l, c.blob, c.blob_len, "#", 1) == NULL);
	op_ok(l, CG_EV_COMPARE, &ev);
	CHECK(ev.compare == CG_CMP_SAME_RULES);
	CHECK(cg_doc_compile("bus a 500000\n", &c2));
	CHECK(cg_link_compare(l, c2.blob, c2.blob_len, "x", 1) == NULL);
	op_ok(l, CG_EV_COMPARE, &ev);
	CHECK(ev.compare == CG_CMP_DIFFERENT);

	/* an upload the module refuses: rules compiled for it, then damaged */
	uint8_t bad[CTR_MAX_BLOB];
	memcpy(bad, c.blob, c.blob_len);
	bad[c.blob_len - 1] ^= 0xFF;
	CHECK(cg_link_upload(l, bad, c.blob_len, buf, strlen(buf)) == NULL);
	CHECK(wait_event(l, CG_EV_UPLOAD, &ev, 10000) && !ev.ok && strstr(ev.text, "CRC"));
	WAIT_FOR(l, !snap.st.running && snap.st.cfg_err == CTR_ST_VERIFY + CTR_E_CRC, 1000);
	CHECK(cg_link_upload(l, c.blob, c.blob_len, buf, strlen(buf)) == NULL);
	op_ok(l, CG_EV_UPLOAD, &ev);

	/* monitor: received, then sent frames too */
	CHECK(cg_link_monitor(l, 1, 0) == NULL);
	WAIT_FOR(l, snap.monitor_on && !snap.monitor_sent, 1000);
	say(&dev, "can0 1A0#1122334455667788\ncan1 3E8#0300000000000000\n");
	cg_rec rec[64];
	int n = 0, got_a = 0, got_b = 0, got_tx = 0;
	for (int i = 0; i < 100 && !(got_a && got_b); i++) {
		n = cg_link_read_monitor(l, rec, 64);
		for (int k = 0; k < n; k++) {
			CHECK(!rec[k].tx);
			if (rec[k].f.bus == 0 && rec[k].f.id == 0x1A0 && rec[k].f.dlc == 8 && rec[k].f.data[7] == 0x88) got_a = 1;
			if (rec[k].f.bus == 1 && rec[k].f.id == 0x3E8) got_b = 1;
		}
		SDL_Delay(10);
	}
	CHECK(got_a && got_b);
	CHECK(cg_link_monitor(l, 1, 1) == NULL);
	WAIT_FOR(l, snap.monitor_sent, 1000);
	say(&dev, "can0 1A0#AA\n");
	for (int i = 0; i < 100 && !got_tx; i++) {
		n = cg_link_read_monitor(l, rec, 64);
		for (int k = 0; k < n; k++)
			if (rec[k].tx && rec[k].f.bus == 1 && rec[k].f.id == 0x4B0 && rec[k].f.data[0] == 0xAA) got_tx = 1;
		SDL_Delay(10);
	}
	CHECK(got_tx);

	/* operations work while frames stream in */
	for (int i = 0; i < 200; i++) say(&dev, "can0 7F0#00\n");
	CHECK(cg_link_download(l) == NULL);
	op_ok(l, CG_EV_DOWNLOAD, &ev);
	CHECK(ev.data && !strcmp(ev.data, buf));
	cg_event_free(&ev);

	/* variables */
	cg_link_set_vars_polling(l, 1);
	say(&dev, "can0 280#0064401F00000000\n");
	int rpm = -1;
	for (int i = 0; i < c.nvars; i++)
		if (!strcmp(c.var_name[i], "rpm")) rpm = i;
	CHECK(rpm >= 0);
	if (rpm >= 0) WAIT_FOR(l, snap.have_vars && snap.vars[rpm] != 0 && snap.vars_age_ms < 600, 2000);

	/* send and monitor off */
	CHECK(cg_link_monitor(l, 0, 0) == NULL);
	WAIT_FOR(l, !snap.monitor_on, 1000);
	ctr_frame f = {0};
	f.bus = 1;
	f.id = 0x123;
	f.dlc = 2;
	f.data[0] = 0xDE;
	f.data[1] = 0xAD;
	CHECK(cg_link_send(l, &f) == NULL);
	op_ok(l, CG_EV_SEND, &ev);
	for (int i = 0; i < 100 && !out_has(&dev, "can1 123#DEAD\n"); i++) SDL_Delay(10);
	CHECK(out_has(&dev, "can1 123#DEAD\n"));
	f.id = 0x800;
	CHECK(cg_link_send(l, &f) != NULL);
	f.id = 0x123;

	/* monitor on and send asked for together: the sent frame is in the trace */
	for (int rep = 0; rep < 5; rep++) {
		while (cg_link_read_monitor(l, rec, 64)) {}
		CHECK(cg_link_monitor(l, 1, 1) == NULL && cg_link_send(l, &f) == NULL);
		op_ok(l, CG_EV_SEND, &ev);
		/* records still on their way from an earlier step may come first */
		int found = 0;
		for (int i = 0; i < 200 && !found; i++, SDL_Delay(5)) {
			n = cg_link_read_monitor(l, rec, 64);
			for (int k = 0; k < n; k++)
				if (rec[k].tx && rec[k].f.id == 0x123) found = 1;
		}
		CHECK(found);
		CHECK(cg_link_monitor(l, 0, 0) == NULL);
		WAIT_FOR(l, !snap.monitor_on, 1000);
	}
	f.id = 0x123;

	/* erase; a send is then refused by the module */
	CHECK(cg_link_erase(l) == NULL);
	op_ok(l, CG_EV_ERASE, &ev);
	cg_link_snapshot(l, &snap);
	CHECK(!snap.st.running && !snap.have_config && !snap.have_vars);
	f.id = 0x123;
	CHECK(cg_link_send(l, &f) == NULL);
	CHECK(wait_event(l, CG_EV_SEND, &ev, 2000) && !ev.ok);

	/* disconnect and again */
	CHECK(cg_link_disconnect(l) == NULL);
	CHECK(wait_event(l, CG_EV_DISCONNECTED, &ev, 2000));
	cg_link_snapshot(l, &snap);
	CHECK(snap.state == CG_DISCONNECTED && snap.have_status);
	connect_ok(l, dev.link);

	/* disconnect in the middle of an upload cancels it */
	static char big[40000];
	big_rules(big, 38000, &c2);
	CHECK(cg_link_upload(l, c2.blob, c2.blob_len, big, strlen(big)) == NULL);
	CHECK(cg_link_disconnect(l) == NULL);
	CHECK(wait_event(l, CG_EV_UPLOAD, &ev, 2000) && !ev.ok && strstr(ev.text, "cancelled"));
	CHECK(wait_event(l, CG_EV_DISCONNECTED, &ev, 2000));
	connect_ok(l, dev.link);

	/* text larger than the module's store is left out */
	static char huge[80000];
	big_rules(huge, 70000, &c2);
	CHECK(cg_link_upload(l, c2.blob, c2.blob_len, huge, strlen(huge)) == NULL);
	op_ok(l, CG_EV_UPLOAD, &ev);
	CHECK(strstr(ev.text, "did not fit"));
	CHECK(cg_link_download(l) == NULL);
	CHECK(wait_event(l, CG_EV_DOWNLOAD, &ev, 3000) && !ev.ok && strstr(ev.text, "not their text"));

	/* the module vanishes in the middle of an upload. It is stopped before the
	 * upload is asked for, so the upload cannot finish first however fast the
	 * machine is; the worker is then waiting for a reply when the module dies. */
	kill(dev.pid, SIGSTOP);
	CHECK(cg_link_upload(l, c2.blob, c2.blob_len, big, strlen(big)) == NULL);
	SDL_Delay(100);
	cg_link_snapshot(l, &snap);
	CHECK(snap.op == CG_OP_UPLOAD && snap.progress < 100);
	seen = 0;
	uint64_t t0 = SDL_GetTicks64();
	stop_dev(&dev, SIGKILL);
	CHECK(wait_event(l, CG_EV_UPLOAD, &ev, 3000) && !ev.ok);
	WAIT_FOR(l, snap.state == CG_LOST && snap.op == CG_OP_NONE, 2000);
	CHECK(SDL_GetTicks64() - t0 < 2000);
	printf("      killed mid-upload: lost after %u ms\n", (unsigned)(SDL_GetTicks64() - t0));
	CHECK((seen & (1u << CG_EV_LOST)) && *snap.error);
	CHECK(cg_link_download(l) != NULL);

	/* a fresh module: connect works again */
	start_dev(&dev);
	connect_ok(l, dev.link);
	CHECK(cg_link_upload(l, c.blob, c.blob_len, buf, strlen(buf)) == NULL);
	op_ok(l, CG_EV_UPLOAD, &ev);

	/* a silent module (stopped, port still open) is lost within about a second */
	SDL_Delay(300);
	seen = 0;
	t0 = SDL_GetTicks64();
	kill(dev.pid, SIGSTOP);
	CHECK(wait_event(l, CG_EV_LOST, &ev, 3000));
	printf("      silent module: lost after %u ms\n", (unsigned)(SDL_GetTicks64() - t0));
	CHECK(SDL_GetTicks64() - t0 < 1500);
	kill(dev.pid, SIGCONT);
	connect_ok(l, dev.link);

	/* and the same while idle but vanishing */
	t0 = SDL_GetTicks64();
	stop_dev(&dev, SIGKILL);
	CHECK(wait_event(l, CG_EV_LOST, &ev, 3000) && SDL_GetTicks64() - t0 < 2000);
	cg_link_destroy(l);

	/* a UI that does not drain: drops are counted, nothing vanishes unnoticed */
	l = cg_link_create(16);
	start_dev(&dev);
	connect_ok(l, dev.link);
	CHECK(cg_link_monitor(l, 1, 0) == NULL);
	WAIT_FOR(l, snap.monitor_on, 1000);
	for (int i = 0; i < 100; i++) {
		say(&dev, "can0 111#22\n");
		SDL_Delay(1);
	}
	WAIT_FOR(l, snap.mon_dropped + snap.st.mon_lost + 16 == 100, 3000);
	CHECK(snap.mon_dropped > 0);
	CHECK(cg_link_read_monitor(l, rec, 64) == 16);

	/* reboot closes the port; simdev exits */
	CHECK(cg_link_reboot(l) == NULL);
	op_ok(l, CG_EV_REBOOT, &ev);
	cg_link_snapshot(l, &snap);
	CHECK(snap.state == CG_DISCONNECTED);
	stop_dev(&dev, SIGTERM);

	/* destroy with work in hand */
	start_dev(&dev);
	connect_ok(l, dev.link);
	CHECK(cg_link_upload(l, c.blob, c.blob_len, big, strlen(big)) == NULL);
	cg_link_destroy(l);
	l = cg_link_create(0);
	CHECK(cg_link_connect(l, dev.link) == NULL);
	cg_link_destroy(l);
	cg_link_destroy(NULL);
	stop_dev(&dev, SIGTERM);
	t_rmdir();
	return t_done("test_link");
}
