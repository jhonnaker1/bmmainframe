/*
 * headless.c - runs the mainframe on a PC without a screen, by a script on
 * its standard input:
 *
 *   ipl [ADDRESS]          wait SECONDS TEXT     type TEXT (and Enter)
 *   terminal N             run SECONDS           press clear|enter|pf3|pa1
 *   screen                 submit FILE           reply TEXT (as "type", to the
 *   mount ADDRESS FILE [ring]
 *   save, dump                                   last *nn message: r nn,TEXT)
 *   makedisk ADDRESS SERIAL
 *   job FILE NAME COUNT [SERIAL=TAPE ...]        submits it, answers what
 *                                 installing MVS asks, mounts tapes at 170, and
 *                                 waits until COUNT jobs of this NAME ended
 *
 * What a typewriter prints is shown, after a "|".
 * Seconds are the mainframe's. With "headless CONFIG". It returns 1 when
 * a text doesn't come.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../../src/host.h"
#include "../../src/port/mainframe.h"
#include "../../src/port/newdisk.h"
#include "../../src/port/simh.h"
#include "../../src/port/terminals.h"

static double now;

double host_time(void) { return now; }
void host_sleep_us(unsigned us) { (void) us; }
void host_yield(void) {}
void host_sim_ran(double until) { (void) until; }
int host_tcp_listen(int port) { (void) port; return 0; }
int host_tcp_accept(void) { return -1; }
int host_tcp_recv(int c, void *b, unsigned n) { (void) c; (void) b; (void) n; return -1; }
int host_tcp_send(int c, const void *b, unsigned n) { (void) c; (void) b; (void) n; return -1; }
void host_tcp_close(int c) { (void) c; }
int host_tcp_connect(const char *h, const char *p) { (void) h; (void) p; return -1; }
int host_tcp_ended(int c) { (void) c; return 0; }
int host_tcp_open_port(int port) { (void) port; return -1; }
int host_tcp_port_accept(int l, uint32_t *a, int *p) { (void) l; (void) a; (void) p; return -1; }
void host_tcp_close_port(int l) { (void) l; }
int host_tcp_resolve(const char *n, uint32_t *a) { (void) n; (void) a; return 0; }
int host_run_in_background(void (*fn)(void *arg), void *arg) { (void) fn; (void) arg; return 0; }
int host_network_address(char *a, unsigned n) { (void) a; (void) n; return 0; }

static int shown;

static void show(void)
{
	struct term3270 *t = terminal(shown);
	int row;
	printf("---- %03X, cursor %d,%d, lock %d\n", terminal_address(shown),
	       t->cursor / 80 + 1, t->cursor % 80 + 1, t->lock);
	for (row = 0; row < T3270_ROWS; row++) {
		char line[T3270_COLS + 1];
		t3270_line(t, row, line);
		if (line[0] != '\0')
			printf("%2d %s\n", row + 1, line);
	}
}

static int find(const char *text)
{
	int row;
	for (row = 0; row < T3270_ROWS; row++) {
		char line[T3270_COLS + 1];
		t3270_line(terminal(shown), row, line);
		if (strstr(line, text) != NULL)
			return 1;
	}
	return 0;
}

/* ---- A typewriter's paper, and answers for "job" --------------------------------------- */

static struct {
	int active, ended, count;
	char name[16], tapes[256], mounted[16];
} job;

static int type(const char *text);

/* Mounts the tape with a volume serial number, or the first one. */
static void set_tape(const char *serial)
{
	char list[256], *p;
	int i;
	snprintf(list, sizeof list, "%s", job.tapes);
	for (p = strtok(list, " "); p != NULL; p = strtok(NULL, " ")) {
		char *file = strchr(p, '=');
		if (file == NULL)
			continue;
		*file++ = '\0';
		if (serial[0] != '\0' && strncmp(serial, p, strlen(p)) != 0)
			continue;
		for (i = 0; i < mf_device_count(); i++)
			if (mf_device(i)->address == 0x170 && strcmp(job.mounted, p) != 0) {
				const char *why;
				mf_set_ring(i, strcmp(p, "STAGE1") == 0);
				why = mf_mount(i, file);
				printf("mounted %s: %s\n", file, why != NULL ? why : "ok");
				snprintf(job.mounted, sizeof job.mounted, "%s", p);
			}
		return;
	}
}

static void job_line(const char *line)
{
	static const struct { const char *id, *reply; } answers[] = {
		{"IEF238D", "170"}, {"IEF166D", "y"}, {"ICK003D", "u"}, {"IEC507D", "u"}, {"IEH841D", "u"},
	};
	char text[40];
	const char *p, *star = strchr(line, '*');
	unsigned i;
	snprintf(text, sizeof text, "HASP395 %s", job.name);
	if ((p = strstr(line, text)) != NULL && p[strlen(text)] == ' ' && strstr(p, "ENDED") != NULL)
		job.ended++;
	if ((p = strstr(line, " M 170,")) != NULL)
		set_tape(p + 7);
	if (star == NULL || star[1] < '0' || star[1] > '9' || star[3] != ' ')
		return;
	for (i = 0; i < sizeof answers / sizeof answers[0]; i++)
		if (strncmp(star + 4, answers[i].id, 7) == 0) {
			if (i == 0 && job.mounted[0] == '\0')
				set_tape("");
			snprintf(text, sizeof text, "r %.2s,%s", star + 1, answers[i].reply);
			if (type(text))
				t3270_send_aid(terminal(shown), T3270_ENTER);
		}
}

/* Shows what came on the paper. The last line isn't complete yet. */
static void paper(void)
{
	enum { ROWS = T3270_ROWS - 3 };
	static char old[ROWS][T3270_COLS + 1];
	static unsigned changes;
	static int before = -1;
	char rows[ROWS][T3270_COLS + 1];
	int row, moved;
	if (terminal(shown) == NULL || terminal(shown) != console_terminal(0))
		return;
	if (before == shown && terminal(shown)->changes == changes)
		return;
	before = shown;
	changes = terminal(shown)->changes;
	memset(rows, 0, sizeof rows);
	for (row = 0; row < ROWS; row++)
		t3270_line(terminal(shown), row, rows[row]);
	for (moved = 0; moved < ROWS; moved++) {
		for (row = 0; row < ROWS - moved && strcmp(old[row + moved], rows[row]) == 0; row++)
			;
		if (row == ROWS - moved)
			break;
	}
	if (moved == ROWS)
		printf("| ...\n");
	memcpy(old, rows, sizeof old);
	for (row = ROWS - moved; row < ROWS; row++) {
		printf("| %s\n", old[row]);
		if (job.active)
			job_line(old[row]);
	}
}

static int run(double seconds, const char *text)
{
	double end = now + seconds, saved = now;
	while (now < end) {
		mf_run(now + 1.0 / 60.0);
		now += 1.0 / 60.0;
		paper();
		if (job.active && job.ended >= job.count)
			return 1;
		if (mf_state() != MF_RUNNING) {
			printf("stopped, state %d\n", mf_state());
			return text == NULL;
		}
		if (now - saved > 1.0) {
			mf_save();
			saved = now;
		}
		if (text != NULL && find(text))
			return 1;
	}
	return text == NULL;
}

static int type(const char *text)
{
	int i;
	struct term3270 *t = terminal(shown);
	for (i = 0; i < 300 && t->lock != T3270_UNLOCKED; i++) {
		t3270_press(t, T3270_RESET);
		run(0.02, NULL);
	}
	if (t->lock != T3270_UNLOCKED) {
		printf("the keyboard is locked (%d)\n", t->lock);
		return 0;
	}
	for (; *text != '\0'; text++)
		t3270_type(t, t3270_from_ascii((unsigned char) *text));
	return 1;
}

int main(int argc, char **argv)
{
	char line[256], error[200];
	int i;
	struct timespec t0, t1;
	if (argc != 2)
		return 2;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (mf_power_on(argv[1], error, sizeof error) != 0) {
		printf("%s\n", error);
		return 2;
	}
	for (i = 0; i < mf_device_count(); i++) {
		const struct mf_device *d = mf_device(i);
		printf("%03X %-6s %s%s%s\n", d->address, d->type, d->online ? "" : "OFF ",
		       d->problem != NULL ? d->problem : "", d->path);
	}
	terminals_start(LOCAL_TERMINALS);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	while (fgets(line, sizeof line, stdin) != NULL) {
		char word[16] = "", *rest;
		line[strcspn(line, "\n")] = '\0';
		if (sscanf(line, "%15s", word) != 1 || word[0] == '#')
			continue;
		rest = line + strlen(word);
		if (*rest == ' ')
			rest++;
		if (strcmp(word, "ipl") == 0) {
			if (mf_ipl((unsigned) strtoul(rest, NULL, 16)) != 0) {
				printf("can't IPL\n");
				return 1;
			}
		} else if (strcmp(word, "wait") == 0) {
			char *text;
			double s = strtod(rest, &text);
			int ok = run(s, text + 1);
			clock_gettime(CLOCK_MONOTONIC, &t1);
			printf("%7.2f %-4s %s  (%.2f s here, %.1f M instructions, idle %.1f s)\n", now,
			       ok ? "ok" : "FAIL", text + 1,
			       (double) (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9,
			       simh_instructions() / 1e6, simh_idle_seconds());
			if (!ok) {
				show();
				return 1;
			}
		} else if (strcmp(word, "run") == 0) {
			run(atof(rest), NULL);
		} else if (strcmp(word, "type") == 0) {
			if (!type(rest))
				return 1;
			t3270_send_aid(terminal(shown), T3270_ENTER);
		} else if (strcmp(word, "reply") == 0) {
			char last[8] = "01", text[256];
			int row;
			for (row = 0; row < T3270_ROWS; row++) {
				char l[T3270_COLS + 1], *star;
				t3270_line(terminal(shown), row, l);
				star = strchr(l, '*');
				if (star != NULL && star[1] >= '0' && star[1] <= '9')
					snprintf(last, sizeof last, "%.2s", star + 1);
			}
			snprintf(text, sizeof text, "r %s,%.200s", last, rest);
			if (!type(text))
				return 1;
			t3270_send_aid(terminal(shown), T3270_ENTER);
		} else if (strcmp(word, "press") == 0) {
			if (!type(""))
				return 1;
			t3270_send_aid(terminal(shown), strcmp(rest, "clear") == 0 ? T3270_CLEAR
			               : strncmp(rest, "pf", 2) == 0 ? t3270_pf(atoi(rest + 2))
			               : strncmp(rest, "pa", 2) == 0 ? T3270_PA1 : T3270_ENTER);
		} else if (strcmp(word, "terminal") == 0) {
			shown = atoi(rest);
			if (terminal(shown) == NULL)
				return 1;
		} else if (strcmp(word, "submit") == 0) {
			if (mf_submit(rest) != 0) {
				printf("can't submit %s\n", rest);
				return 1;
			}
		} else if (strcmp(word, "mount") == 0 || strcmp(word, "makedisk") == 0) {
			char what[256] = "", ring[8] = "";
			unsigned address = 0;
			const char *why = "there is no such device";
			sscanf(rest, "%x %255s %7s", &address, what, ring);
			for (i = 0; i < mf_device_count(); i++) {
				const struct disk_model *m;
				int n = 0;
				if (mf_device(i)->address != address)
					continue;
				if (word[0] == 'm' && word[1] == 'o') {
					mf_set_ring(i, ring[0] != '\0');
					why = mf_mount(i, what);
					break;
				}
				while ((m = disk_model(n)) != NULL && !mf_disk_fits(i, m))
					n++;
				why = m != NULL ? mf_make_disk(i, m, what, NULL) : "no model";
				break;
			}
			printf("%s: %s\n", line, why != NULL ? why : "ok");
			if (why != NULL)
				return 1;
		} else if (strcmp(word, "job") == 0) {
			char file[256];
			int used = 0;
			memset(&job, 0, sizeof job);
			if (sscanf(rest, "%255s %15s %d %n", file, job.name, &job.count, &used) < 3)
				return 1;
			snprintf(job.tapes, sizeof job.tapes, "%s", rest + used);
			if (strcmp(file, "-") != 0 && mf_submit(file) != 0) {
				printf("can't submit %s\n", file);
				return 1;
			}
			job.active = 1;
			run(7200, NULL);
			job.active = 0;
			clock_gettime(CLOCK_MONOTONIC, &t1);
			printf("%7.2f %-4s job %s  (%.2f s here)\n", now,
			       job.ended >= job.count ? "ok" : "FAIL", job.name,
			       (double) (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9);
			if (job.ended < job.count)
				return 1;
			run(5, NULL);
		} else if (strcmp(word, "screen") == 0) {
			show();
		} else if (strcmp(word, "dump") == 0) {
			simh_dump();
		} else if (strcmp(word, "save") == 0) {
			printf("saved: %d\n", mf_save());
		} else {
			printf("what is %s?\n", word);
			return 1;
		}
	}
	mf_power_off();
	return 0;
}
