/*
 * platform.c - the frame loop, and what the Pi does for the mainframe.
 *
 * On top of the Circle kernel services in src/host.h: switches the emulated
 * System/370 on with a configuration file from the card (mainframe.c), loads
 * its operating system, and runs it, showing one of its terminals. The
 * terminals are term3270.c and terminals.c, the picture screen.c, the keyboard
 * input.c, the alarm audio.c, the menu menu.c and osd.c.
 *
 * The mainframe runs in slices of a sixtieth of a second, between which the
 * keyboard, the network's terminals and the web UI are seen to, and the
 * picture is shown if it changed. Nothing waits for the display: a mainframe
 * has no frames, and every wait would be time it can't compute in. It runs
 * on while a menu is open.
 *
 * Settings: the mainframe's (which system, how it is started, the terminal's
 * colours) and BMMainframe's (video, sound volume, network) are kept in
 * bmmainframe.cfg in the card's root; a profile has the mainframe's of its own
 * (profiles.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../host.h"
#include "bmmainframe.h"
#include "diskcache.h"
#include "mainframe.h"
#include "newdisk.h"
#include "osd.h"
#include "profiles.h"
#include "screen_capture.h"
#include "shutdown.h"
#include "simh.h"
#include "cardport.h"
#include "netconsole.h"
#include "tcpip.h"
#include "terminals.h"
#include "../update/update.h"
#include "web_devices.h"

#define SLICE (1.0 / 60.0)
#define NETWORK_SLICE (SLICE / 5)

/* ---- Settings ---------------------------------------------------------------- */

const char *bmmainframe_sd_root(void)
{
	return host_option("root", "/");
}

void bmmainframe_card_path(char *path, unsigned size, const char *dir, const char *name)
{
	const char *root = bmmainframe_sd_root();
	size_t len = strlen(root);
	snprintf(path, size, "%s%s%s%s%s", root, len > 0 && root[len - 1] == '/' ? "" : "/",
	         dir, dir[0] ? "/" : "", name);
}

int bmmainframe_setting_on(const char *name, int default_value)
{
	return bmmainframe_text_on(bmmainframe_option(name, NULL), default_value);
}

int bmmainframe_text_on(const char *value, int default_value)
{
	if (value == NULL || *value == '\0')
		return default_value;
	return strcmp(value, "1") == 0 || strcmp(value, "on") == 0
	    || strcmp(value, "yes") == 0 || strcmp(value, "true") == 0;
}

void bmmainframe_save_setting(const char *name, const char *value)
{
	if (!bmmainframe_option_save(name, value))
		printf("BMMainframe: cannot save %s= in bmmainframe.cfg\n", name);
}

/* ---- Video ------------------------------------------------------------------- */

static uint16_t *fb_pixels;
static int fb_pitch_px;
static int osd_view;
static int updating;            /* the updater has the screen (src/update/) */

uint16_t *bmmainframe_framebuffer(int *pitch_px)
{
	*pitch_px = fb_pitch_px;
	return fb_pixels;
}

static void apply_view(void)
{
	int w, h;
	double aspect;
	if (updating) {
		host_video_set_view(0, 0, 640, 480, 640.0 / 480.0);
		return;
	}
	if (osd_view) {
		host_video_set_view(0, 0, 640, 460, 640.0 / 460.0);
		return;
	}
	bmmainframe_screen_view(&w, &h, &aspect);
	host_video_set_view(0, 0, w, h, aspect * host_option_double("aspect", 1.0));
}

void bmmainframe_osd_view(int on)
{
	osd_view = on;
	apply_view();
	if (!on)
		bmmainframe_screen_copy(TRUE);
}

static void clear_framebuffer(void)
{
	int y;
	for (y = 0; y < BMMAINFRAME_FB_H; y++)
		memset(fb_pixels + y * fb_pitch_px, 0, BMMAINFRAME_FB_W * 2);
}

void bmmainframe_video_settings_changed(void)
{
	if (fb_pixels == NULL)
		return;
	clear_framebuffer();
	apply_view();
	bmmainframe_screen_copy(TRUE);
}

/* Where the host can set the video mode (the Pi 4 and 5), it is a 60 Hz one. */
void bmmainframe_display_mode_changed(void)
{
	host_display_match_rate(60.0);
	bmmainframe_sound_open();
	apply_view();
}

/* ---- The system -------------------------------------------------------------- */

#define SYSTEMS_FOLDER "mainframe"

static char error_text[200];
static char status_text[24];           /* what it waits for (screen.c) */

static int has_ext(const char *path, const char *ext)
{
	const char *dot = strrchr(path, '.');
	return dot != NULL && strcasecmp(dot, ext) == 0;
}

/* Whether a configuration is a whole system's: it says how much memory there
   is. TK4- and TK5 have others beside it, which it includes. */
static int is_whole_config(const char *path)
{
	char line[256];
	int found = FALSE;
	FILE *f = fopen(path, "r");
	if (f == NULL)
		return FALSE;
	while (!found && fgets(line, sizeof line, f) != NULL)
		found = strncasecmp(line + strspn(line, " \t"), "MAINSIZE", 8) == 0;
	fclose(f);
	return found;
}

/* The first configuration file, by name, in FOLDER: one of a whole system, or
   else any. */
static int first_config(const char *folder, char *path, size_t size)
{
	char best[128] = "", file[512];
	int best_whole = FALSE;
	struct dirent *e;
	DIR *dir = opendir(folder);
	if (dir == NULL)
		return FALSE;
	while ((e = readdir(dir)) != NULL) {
		int whole;
		if (e->d_name[0] == '.' || !has_ext(e->d_name, ".cnf") || strlen(e->d_name) >= sizeof best)
			continue;
		snprintf(file, sizeof file, "%s/%s", folder, e->d_name);
		whole = is_whole_config(file);
		if (best[0] == '\0' || whole > best_whole
		    || (whole == best_whole && strcasecmp(e->d_name, best) < 0)) {
			strcpy(best, e->d_name);
			best_whole = whole;
		}
	}
	closedir(dir);
	if (best[0] == '\0')
		return FALSE;
	return (size_t) snprintf(path, size, "%s/%s", folder, best) < size;
}

/* The configuration of the system in the folder NAME of the mainframe folder:
   there, or in its conf folder. */
static int system_config(const char *name, char *path, size_t size)
{
	char folder[256], sub[400];
	bmmainframe_card_path(folder, sizeof folder, "", SYSTEMS_FOLDER);
	snprintf(sub, sizeof sub, "%s/%s/conf", folder, name);
	if (first_config(sub, path, size))
		return TRUE;
	snprintf(sub, sizeof sub, "%s/%s", folder, name);
	return first_config(sub, path, size);
}

/* Without system=, the first system in the card's mainframe folder: each has
   a folder there, with its configuration in it or in its conf folder. */
static int find_system(char *path, size_t size)
{
	char folder[256], found[512], name[128] = "";
	struct dirent *e;
	DIR *dir;
	bmmainframe_card_path(folder, sizeof folder, "", SYSTEMS_FOLDER);
	dir = opendir(folder);
	if (dir == NULL)
		return FALSE;
	while ((e = readdir(dir)) != NULL) {
		if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof name
		    || (name[0] != '\0' && strcasecmp(e->d_name, name) > 0))
			continue;
		if (!system_config(e->d_name, found, sizeof found))
			continue;
		strcpy(name, e->d_name);
		snprintf(path, size, "%s", found);
	}
	closedir(dir);
	return name[0] != '\0';
}

const char *bmmainframe_system(void)
{
	static char found[512];
	const char *system = bmmainframe_option("system", "");
	if (system[0] != '\0') {
		/* system=tk5: a folder's name is enough */
		if (strpbrk(system, "/:") == NULL && !has_ext(system, ".cnf")
		    && system_config(system, found, sizeof found))
			return found;
		return system;
	}
	return find_system(found, sizeof found) ? found : "";
}

/* "/mainframe/mvs38j/conf/tk3.cnf" is mvs38j. */
const char *bmmainframe_system_name(const char *config)
{
	static char name[64];
	const char *end = strrchr(config, '/'), *start;
	if (config[0] == '\0')
		return "(none)";
	if (end != NULL && end - config >= 5 && strncasecmp(end - 5, "/conf", 5) == 0)
		end -= 5;
	if (end == NULL || end == config) {
		snprintf(name, sizeof name, "%s", config);
		return name;
	}
	for (start = end; start > config && start[-1] != '/'; start--)
		;
	snprintf(name, sizeof name, "%.*s", (int) (end - start), start);
	return name;
}

const char *bmmainframe_machine_text(void)
{
	return "IBM System/370";
}

const char *bmmainframe_status_text(void)
{
	return status_text;
}

/* When the mainframe's clock has to do without the network's: the date and
   time in date= ("2026-12-24 18:30"), from when it was switched on. */
static void set_clock(void)
{
	const char *text = bmmainframe_option("date", "2026-01-01 00:00");
	struct tm tm;
	memset(&tm, 0, sizeof tm);
	if (time(NULL) > 1735689600) {     /* 2025: the clock is set */
		simh_set_time(0);
		return;
	}
	if (sscanf(text, "%d-%d-%d %d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
	           &tm.tm_hour, &tm.tm_min) < 3 || tm.tm_year < 1970 || tm.tm_year > 2041)
		tm = (struct tm) {.tm_year = 2026, .tm_mon = 1, .tm_mday = 1};
	tm.tm_year -= 1900;
	tm.tm_mon--;
	simh_set_time(mktime(&tm));
}

static int ipl_pending;
static double ipl_deadline;            /* the clock isn't waited for after this */

static void publish_devices(void);

/* The console on the network too, if that is switched on. */
static void start_console(void)
{
	int port = bmmainframe_setting_on("console", FALSE) ? host_option_int("console_port", NETCONSOLE_PORT) : 0;
	if (port != 0 && ((bmmainframe_setting_on("tn3270", TRUE) && port == host_option_int("tn3270_port", 3270))
	                  || (bmmainframe_setting_on("webui", TRUE) && port == 80) || port < 0 || port > 65535)) {
		printf("BMMainframe: console_port=%d is in use or not a port: the console isn't on the network\n", port);
		port = 0;
	}
	netconsole_start(port);
}

/* Switches the mainframe on with the card's (or the profile's) system. */
static int start_machine(void)
{
	const char *config = bmmainframe_system();
	int i;
	ipl_pending = FALSE;
	shutdown_new_system();
	cardport_start(FALSE);               /* the readers may be others now */
	status_text[0] = '\0';
	if (config[0] == '\0') {
		mf_power_off();
		snprintf(error_text, sizeof error_text,
		         "There is no system in the card's " SYSTEMS_FOLDER " folder");
		publish_devices();
		return -1;
	}
	{
		char tapes[MF_PATH], jobs[MF_PATH];
		bmmainframe_card_path(tapes, sizeof tapes, "", "tapes");
		bmmainframe_card_path(jobs, sizeof jobs, "", "jobs");
		mf_set_card_folders(tapes, jobs);
	}
	if (mf_power_on(config, error_text, sizeof error_text) != 0) {
		publish_devices();
		return -1;
	}
	printf("BMMainframe: %s, %u MB\n", config, mf_memory_mb());
	for (i = 0; i < mf_device_count(); i++) {
		const struct mf_device *d = mf_device(i);
		if (d->problem != NULL)
			printf("BMMainframe: %03X (%s) is off: %s\n", d->address, d->type, d->problem);
	}
	terminals_start(host_option_int("screen_terminals", LOCAL_TERMINALS));
	if (bmmainframe_setting_on("tn3270", TRUE))
		terminals_listen(host_option_int("tn3270_port", 3270));
	tcpip_allow(bmmainframe_setting_on("tcpip", TRUE), bmmainframe_setting_on("webui", TRUE) ? 80 : 0,
	            bmmainframe_setting_on("tn3270", TRUE) ? host_option_int("tn3270_port", 3270) : 0);
	cardport_start(bmmainframe_setting_on("cardport", TRUE));
	start_console();
	publish_devices();
	bmmainframe_screen_copy(TRUE);
	if (bmmainframe_setting_on("autoipl", TRUE)) {
		ipl_pending = TRUE;
		ipl_deadline = host_time() + 30.0;
	}
	return 0;
}

static unsigned ipl_address(void)
{
	return (unsigned) strtoul(bmmainframe_option("ipl", "0"), NULL, 16);
}

int bmmainframe_ipl(void)
{
	char text[60];
	unsigned address = ipl_address();
	ipl_pending = FALSE;
	shutdown_new_system();
	status_text[0] = '\0';
	bmmainframe_release_keys();
	set_clock();
	if (address == 0)
		address = mf_ipl_address();
	if (mf_ipl(address) != 0) {
		snprintf(text, sizeof text, "Can't IPL from %03X", address);
		printf("BMMainframe: %s\n", text);
		osd_notify(text);
		return -1;
	}
	printf("BMMainframe: IPL from %03X\n", address);
	return 0;
}

/* The first IPL waits for the network's clock: the mainframe takes its time
   from it once. */
static void check_ipl(void)
{
	int minute;
	unsigned retry;
	enum host_clock_state clock;
	if (!ipl_pending)
		return;
	clock = host_clock_status(&minute, &retry);
	if (clock != HOST_CLOCK_OFF && minute < 0 && host_time() < ipl_deadline) {
		strcpy(status_text, "Getting the time");
		return;
	}
	bmmainframe_ipl();
}

void bmmainframe_restart_machine(void)
{
	bmmainframe_release_keys();
	if (start_machine() != 0)
		osd_message(error_text, TRUE);
}

void bmmainframe_profile_changed(void)
{
	bmmainframe_release_keys();
	bmmainframe_reload_palette();
	if (start_machine() != 0)
		osd_notify(error_text);
}

int bmmainframe_submit(const char *path)
{
	char text[80];
	const char *slash = strrchr(path, '/');
	int ok = mf_state() == MF_RUNNING && mf_submit(path) == 0;
	if (ok)
		snprintf(text, sizeof text, "In the card reader: %.28s", slash ? slash + 1 : path);
	else
		snprintf(text, sizeof text, "%s", mf_state() != MF_RUNNING ? "The mainframe isn't running"
		                                                         : "The card reader can't take it");
	printf("BMMainframe: %s\n", text);
	osd_notify(text);
	return ok ? 0 : -1;
}

/* ---- Tapes ----------------------------------------------------------------- */

static const char *name_of(const char *path)
{
	const char *slash = strrchr(path, '/');
	return slash != NULL ? slash + 1 : path;
}

int bmmainframe_mount(int n, const char *path)
{
	char text[100];
	const char *why;
	if (n < 0)
		n = mf_empty_drive();
	why = n < 0 ? "there is no empty tape drive" : mf_mount(n, path);
	if (why == NULL)
		snprintf(text, sizeof text, "On tape drive %03X: %.30s", mf_device(n)->address, name_of(path));
	else
		snprintf(text, sizeof text, "%.30s: %s", name_of(path), why);
	printf("BMMainframe: %s%s\n", text, why != NULL ? "" : mf_tape_writable(n) ? " (can be written)"
	                                                                          : " (read only)");
	osd_notify(text);
	publish_devices();
	return why == NULL ? 0 : -1;
}

const char *bmmainframe_make_disk(int n, const struct disk_model *m, const char *volser,
                                  int (*progress)(int percent))
{
	char path[MF_PATH];
	const char *why;
	unsigned address = mf_device(n)->address;
	snprintf(path, sizeof path, "%s", mf_device(n)->path);
	why = mf_make_disk(n, m, volser, progress);
	printf("BMMainframe: blank disk %s (%03X, %s): %s\n", path, address, m->name,
	       why != NULL ? why : "made");
	publish_devices();
	return why;
}

void bmmainframe_unmount(int n)
{
	printf("BMMainframe: tape drive %03X unloaded\n", mf_device(n)->address);
	mf_unmount(n);
	publish_devices();
}

/* The system is done with a tape, or a job has put one on. */
static void check_tapes(void)
{
	char path[MF_PATH], text[80];
	const char *done = mf_command_done();
	int n;
	if (done != NULL) {
		printf("BMMainframe: %s\n", done);
		osd_notify(done);
		publish_devices();
	}
	done = cardport_news();
	if (done != NULL)
		osd_notify(done);
	done = netconsole_news();
	if (done != NULL)
		osd_notify(done);
	while ((n = mf_unloaded(path)) >= 0) {
		snprintf(text, sizeof text, "Off tape drive %03X: %.30s", mf_device(n)->address, name_of(path));
		printf("BMMainframe: %s\n", text);
		osd_notify(text);
		publish_devices();
	}
}

/* ---- Shutting down ------------------------------------------------------------ */

static int power_off_after;

int bmmainframe_shut_down(int power_off)
{
	if (shutdown_start() != 0)
		return -1;
	power_off_after = power_off;
	printf("BMMainframe: shutting the system down\n");
	strcpy(status_text, "Shutting down");
	bmmainframe_show_terminal(0);
	return 0;
}

void bmmainframe_stop_shut_down(void)
{
	shutdown_cancel();
	status_text[0] = '\0';
}

static void check_shutdown(void)
{
	char text[80];
	switch (shutdown_step()) {
	case SHUTDOWN_NOTHING: return;
	case SHUTDOWN_DONE:
		printf("BMMainframe: the system is shut down\n");
		osd_notify("The system is shut down");
		if (power_off_after)
			bmmainframe_request_power(TRUE);
		break;
	case SHUTDOWN_FAILED:
		snprintf(text, sizeof text, "Not shut down. %s: see the console", shutdown_problem());
		printf("BMMainframe: %s\n", text);
		osd_notify(text);
		break;
	}
	status_text[0] = '\0';
}

/* ---- Speed --------------------------------------------------------------- */

static double mips;
static int cpu_busy;                   /* percent */

double bmmainframe_mips(void)
{
	return mips;
}

int bmmainframe_cpu_busy(void)
{
	return cpu_busy;
}

static void measure_speed(double seconds)
{
	static uint64_t last_run;
	static double last_idle;
	uint64_t run = simh_instructions();
	double idle = simh_idle_seconds(), busy = seconds - (idle - last_idle);
	cpu_busy = (int) (busy / seconds * 100.0 + 0.5);
	if (cpu_busy < 0)
		cpu_busy = 0;
	if (cpu_busy > 100)
		cpu_busy = 100;
	/* Of the time it worked: waiting is not slow. */
	if (busy > 0.05 * seconds)
		mips = (run - last_run) / busy / 1e6;
	last_run = run;
	last_idle = idle;
}

/* The log's line about the card and USB sticks, for each 10 seconds in which
   they were used (the counts are circle_fatfs_sectorcache_patch.diff's; not
   in the PC simulator). The log's own few writes don't make a line by
   themselves, or it would never stop. From BMAtariST, through BMTRS80. */
/* How often the disks' tracks were in memory, for the log. */
static void report_disks(double now)
{
	static unsigned long last_asked, last_found;
	static double since;
	unsigned long asked, found;
	unsigned mb;
	if (now - since < 10.0)
		return;
	diskcache_stats(&asked, &found, &mb);
	if (asked - last_asked > 100)
		printf("disks: %lu tracks, %lu of them in memory; %u MB kept; the CPU %d%% busy, %.1f MIPS\n",
		       asked - last_asked, found - last_found, mb, cpu_busy, mips);
	last_asked = asked;
	last_found = found;
	since = now;
}

#ifndef BMMAINFRAME_HOST_LIBC
void fatfs_disk_stats(unsigned long long stats[9]);

static void report_card(double now)
{
	static unsigned long long last[9];
	static double since;
	unsigned long long total[9], d[9];
	int i;
	if (now - since < 10.0)
		return;
	fatfs_disk_stats(total);
	for (i = 0; i < 9; i++) {
		d[i] = total[i] - last[i];
		last[i] = total[i];
	}
	if (d[2] != 0 || d[4] > 10)
		printf("card: %llu reads (%llu cached), %llu KB in %.2f s; "
		       "%llu writes (%llu of one sector), %llu KB in %.2f s, slowest %.0f ms; "
		       "the CPU %d%% busy, %.1f MIPS\n",
		       d[0], d[1], d[2] / 2, d[3] / 1e6,
		       d[4], d[5], d[6] / 2, d[7] / 1e6, total[8] / 1e3, cpu_busy, mips);
	since = now;
}
#else
static void report_card(double now)
{
	(void) now;
}
#endif

/* ---- Disk activity -------------------------------------------------------- */

static int da_enabled = -1;

int bmmainframe_disk_activity(void)
{
	if (da_enabled < 0)
		da_enabled = host_option_int("disk_activity", 1) != 0;
	return da_enabled;
}

void bmmainframe_set_disk_activity(int on)
{
	da_enabled = on != 0;
}

static int disk_light;

int bmmainframe_disk_light(void)
{
	return disk_light;
}

static void check_disk_light(void)
{
	static unsigned last;
	static double lit_until;
	unsigned now = mf_disk_activity();
	if (now != last)
		lit_until = host_time() + 0.1;
	last = now;
	disk_light = host_time() < lit_until;
}

/* ---- Files ---------------------------------------------------------------- */

/* The mainframe's disks are written a track at a time, in memory first. The
   Pi can be switched off at any time, so everything is pushed out to the card
   once a second. */
static void sync_files(void)
{
	static int failed;
	int fd, bad = mf_save() != 0;
	if (bad && !failed)
		osd_notify("Can't write to the card!");
	failed = bad;
	fflush(NULL);
	for (fd = 3; fd < 100; fd++)
		fsync(fd);
}

/* ---- Starting a file ------------------------------------------------------ */

/* A file on a USB stick comes from the web UI as the stick's own path
   ("USB:/x.jcl"); it is used as the card's folder for the stick
   ("/USB:/x.jcl", fswrap.c), as the menu has it, so bmmainframe.cfg names it
   the same way. */
static const char *image_path(const char *path)
{
	static char usb_path[620];
	if (path[0] != '/' && strncasecmp(path, "USB", 3) == 0 && strchr(path, ':') != NULL) {
		snprintf(usb_path, sizeof usb_path, "/%s", path);
		return usb_path;
	}
	return path;
}

/* The web UI's "start this file": a job goes in the card reader, a
   tape on an empty drive, a configuration file is the system to run from now on. */
static void autostart(const char *path)
{
	path = image_path(path);
	printf("Web UI: starting %s\n", path);
	if (has_ext(path, ".cnf")) {
		bmmainframe_save_setting("system", path);
		bmmainframe_release_keys();
		if (start_machine() != 0)
			osd_notify(error_text);
		return;
	}
	if (has_ext(path, ".het") || has_ext(path, ".aws")) {
		bmmainframe_mount(-1, path);
		return;
	}
	bmmainframe_submit(path);
}

/* ---- The web UI's list of devices ------------------------------------------- */

/* Copied under a lock, for its core. */
static struct bmmainframe_web_device web_devices[MF_DEVICES];
static int web_device_n;
static char web_lock;

static void lock_devices(void)
{
	while (__atomic_test_and_set(&web_lock, __ATOMIC_ACQUIRE))
		;
}

static void unlock_devices(void)
{
	__atomic_clear(&web_lock, __ATOMIC_RELEASE);
}

static void publish_devices(void)
{
	int i;
	lock_devices();
	web_device_n = mf_is_on() ? mf_device_count() : 0;
	for (i = 0; i < web_device_n; i++) {
		const struct mf_device *d = mf_device(i);
		const char *slash = strrchr(d->path, '/');
		struct bmmainframe_web_device *w = &web_devices[i];
		w->address = d->address;
		snprintf(w->type, sizeof w->type, "%s", d->type);
		snprintf(w->file, sizeof w->file, "%.63s", slash ? slash + 1 : d->path);
		snprintf(w->problem, sizeof w->problem, "%s", d->problem ? d->problem : "");
	}
	unlock_devices();
}

int bmmainframe_web_device(int n, struct bmmainframe_web_device *device)
{
	int ok;
	lock_devices();
	ok = n >= 0 && n < web_device_n;
	if (ok)
		*device = web_devices[n];
	unlock_devices();
	return ok;
}

/* ---- Requests from the web UI ------------------------------------------ */

static volatile int request_power = -1;   /* 0 reboot, 1 power off */
static volatile int request_coldstart = FALSE;
static char autostart_path[600];
static volatile int request_autostart = FALSE;

void bmmainframe_request_power(int power_off)
{
	request_power = power_off ? 1 : 0;
}

/* Called by the web UI. */
void bmmainframe_request_coldstart(void)
{
	request_coldstart = TRUE;
}

/* Called by the web UI ("start this file"), on core 0: the emulator takes
   it up between frames (handle_requests()). One at a time. */
void emu_autostart_interrupt(const char *path)
{
	if (request_autostart)
		return;
	snprintf(autostart_path, sizeof autostart_path, "%s", path);
	__sync_synchronize();
	request_autostart = TRUE;
}

int bmmainframe_pending_requests(void)
{
	return request_power >= 0 || request_coldstart || request_autostart
	       || bmmainframe_profile_request_pending();
}

static void power(int off)
{
	printf("%s\n", off ? "Shutting down" : "Rebooting");
	mf_power_off();
	sync_files();
	host_tcp_close_all();
	if (off)
		host_power_off();
	else
		host_reboot();
}

static void handle_requests(void)
{
	bmmainframe_do_captures();
	bmmainframe_do_profile_request(PROFILES_PLAYING);
	if (request_autostart) {
		__sync_synchronize();
		autostart(autostart_path);
		request_autostart = FALSE;
	}
	if (request_coldstart) {
		request_coldstart = FALSE;
		printf("Web UI: IPL\n");
		bmmainframe_ipl();
	}
	if (request_power >= 0) {
		int off = request_power;
		request_power = -1;
		power(off);
	}
}

/* The updater takes the screen, before the machine starts, or gives it back. */
void bmmainframe_updating(int on)
{
	updating = on;
	clear_framebuffer();
	apply_view();
}

static double last_sync_time;

/*
 * Runs the mainframe for SECONDS, and passes on what comes and goes over the
 * network. On the Pi the network's tasks run on this core, when it sleeps or
 * with a new picture: with the CPU busy and the same picture they wouldn't at
 * all. So they get a turn every few milliseconds, a longer one while somebody
 * is connected.
 */
static enum mf_state run_mainframe(double seconds)
{
	double end = host_time() + seconds;
	enum mf_state state;
	for (;;) {
		double now = host_time(), until = end;
		int connected = terminals_remote() + tcpip_connections() + cardport_connections()
			+ netconsole_connections() > 0
			|| host_webui_busy();
		if (until > now + NETWORK_SLICE)
			until = now + NETWORK_SLICE;
		state = mf_run(until);
		terminals_network();
		netconsole_network();
		tcpip_network();
		cardport_network();
		host_run_tasks(connected ? 200 : 50);
		if (state != MF_RUNNING || until >= end || host_time() >= end)
			return state;
	}
}

void bmmainframe_idle(void)
{
	double now = host_time();
	if (updating) {
		bmmainframe_refuse_captures();
			bmmainframe_do_profile_request(PROFILES_UPDATING);
		if (request_power >= 0)
			power(request_power);
		return;
	}
	/* The mainframe runs on behind a menu; most of a frame, so that the menu
	   still answers at once. */
	run_mainframe(SLICE * 0.75);
	check_tapes();
	check_shutdown();
	bmmainframe_feed_sound();
	if (now - last_sync_time >= 1.0) {
		last_sync_time = now;
		sync_files();
		bmmainframe_check_usb_sticks();
	}
	/* The picture is still there under a menu, which needn't close. */
	bmmainframe_do_captures();
	bmmainframe_do_profile_request(PROFILES_IN_MENU);
	if (request_power >= 0)
		handle_requests();
}

/* ---- Starting ----------------------------------------------------------- */

static void show_network_address(void)
{
	static int shown;
	char address[32], text[96];
	if (shown || !host_network_address(address, sizeof(address)))
		return;
	shown = TRUE;
	if (bmmainframe_setting_on("tn3270", TRUE))
		printf("BMMainframe: 3270 terminals: %s:%d\n", address, host_option_int("tn3270_port", 3270));
	if (!bmmainframe_setting_on("webui", TRUE))
		return;
	snprintf(text, sizeof(text), "Web UI: http://%s/", address);
	printf("BMMainframe: %s\n", text);
	osd_notify(text);
}

/* The terminals' alarms, and the mainframe stopping by itself. */
static void check_alarms(void)
{
	static unsigned rung[SHOWN_TERMINALS];
	static enum mf_state last;
	enum mf_state now = mf_state();
	int n;
	for (n = 0; n < terminals_shown(); n++) {
		if (terminal(n)->alarms != rung[n] && terminal(n)->alarms != 0)
			bmmainframe_beep();
		rung[n] = terminal(n)->alarms;
	}
	if (now != last && last == MF_RUNNING && (now == MF_STOPPED || now == MF_FAILED)) {
		unsigned psw[2];
		mf_psw(psw);
		printf("BMMainframe: stopped, PSW %08X %08X\n", psw[0], psw[1]);
		osd_notify("The mainframe has stopped");
	}
	last = now;
}

/* The mainframe can't be switched on: says why. The menu still works, and the
   web UI, to copy a system to the card. */
static void stopped(const char *why)
{
	char text[400];
	snprintf(text, sizeof text, "%s.\n\nCopy a system (its configuration, .cnf, and disk images) "
	         "to a folder in " SYSTEMS_FOLDER " on the card, with the web UI or in a computer, then "
	         "reboot. Pause or Ctrl+F12 opens the menu.", why);
	printf("BMMainframe: %s\n", why);
	for (;;) {
		osd_open();
		osd_message(text, FALSE);
		while (!bmmainframe_read_input()) {
			bmmainframe_idle();
			handle_requests();
			host_video_present(TRUE);
			if (mf_is_on()) {       /* another profile's can */
				osd_close();
				return;
			}
		}
		osd_close();
		bmmainframe_menu();
		if (mf_is_on())
			return;
	}
}

void bmmainframe_main(void)
{
	int pitch;
	double last_second;

	if (host_video_init(BMMAINFRAME_FB_W, BMMAINFRAME_FB_H, &fb_pixels, &pitch) != 0) {
		printf("BMMainframe: no display\n");
		for (;;)
			host_sleep_us(1000000);
	}
	fb_pitch_px = pitch / 2;
	bmmainframe_profiles_start();
	clear_framebuffer();
	bmmainframe_screen_init(fb_pixels, fb_pitch_px);
	apply_view();
	host_display_match_rate(60.0);
	host_video_present(TRUE);

	bmmainframe_sound_open();
	/* An update waiting on the card shows its screen before the machine starts,
	   and reboots if it is installed. */
	update_run_if_pending();
	{
		size_t size = 0;
		void *memory = host_cache_memory(&size);
		diskcache_init(memory, size);
		printf("BMMainframe: %u MB to keep disk tracks in\n", memory != NULL ? (unsigned) (size >> 20) : 0);
	}
	if (start_machine() != 0)
		stopped(error_text);
	apply_view();
	if (bmmainframe_profiles_message()[0] != '\0')
		osd_notify(bmmainframe_profiles_message());

	last_second = host_time();
	for (;;) {
		double now = host_time();
		int changed;

		if (bmmainframe_read_input()) {
			bmmainframe_release_keys();
			bmmainframe_menu();
			apply_view();
			bmmainframe_screen_copy(TRUE);
			host_video_present(TRUE);
			now = last_second = host_time();
			measure_speed(1.0);
		}

		check_ipl();
		if (run_mainframe(SLICE) != MF_RUNNING) {
			/* The terminals can still be typed on. */
			simh_run_devices(200);
			host_video_present(TRUE);
		}
		check_tapes();
		check_shutdown();
		check_alarms();
		check_disk_light();
		bmmainframe_feed_sound();

		changed = bmmainframe_screen_copy(FALSE);
		if (osd_draw_notification(fb_pixels, fb_pitch_px, BMMAINFRAME_PICTURE_W,
		                          BMMAINFRAME_PICTURE_H)) {
			bmmainframe_screen_dirty_bottom();
			changed = TRUE;
		}
		if (changed)
			host_video_present(FALSE);

		now = host_time();
		if (now - last_second >= 1.0) {
			measure_speed(now - last_second);
			report_disks(now);
			report_card(now);
			last_second = now;
			sync_files();
			bmmainframe_check_usb_sticks();
			show_network_address();
		}
		handle_requests();
	}
}
