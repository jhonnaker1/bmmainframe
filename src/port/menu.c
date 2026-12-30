/*
 * menu.c - the BMMainframe menu.
 *
 * Pause, Ctrl+F12, a gamepad's Home button or Select+Start open it: the
 * mainframe's system and its IPL, its card reader, the terminal, and
 * BMMainframe's own settings (video, sound, network, power), all kept in
 * bmmainframe.cfg. The mainframe runs on behind it.
 *
 * From BMTI994A's menu.c (after BMCoco's, BMApple2's and BMAtariST's).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "../host.h"
#include "bmmainframe.h"
#include "mainframe.h"
#include "netconsole.h"
#include "newdisk.h"
#include "osd.h"
#include "profiles.h"
#include "shutdown.h"
#include "tapefile.h"
#include "terminals.h"

#ifndef BMMAINFRAME_VERSION
#define BMMAINFRAME_VERSION "dev"
#endif

#define WPA_CONFIG "wpa_supplicant.conf"

/* Something changed that only takes effect after a reboot. */
static int reboot_needed;

/* Where the file browser was last for each kind of file ("" until it's
   first used). */
static char system_dir[256], job_dir[256], tape_dir[256];

/* ---- Settings ---------------------------------------------------------- */

static void save_setting(const char *name, const char *value)
{
	if (!bmmainframe_option_save(name, value))
		osd_message("Cannot save bmmainframe.cfg", TRUE);
}

static void save_setting_int(const char *name, int value)
{
	char text[16];
	snprintf(text, sizeof(text), "%d", value);
	save_setting(name, text);
}

static int setting_on(const char *name, int default_value)
{
	return bmmainframe_setting_on(name, default_value);
}

static unsigned check(int on)
{
	return OSD_ITEM_CHECK | (on ? OSD_ITEM_CHECKED : 0);
}

static void power(int off)
{
	bmmainframe_request_power(off);
	bmmainframe_idle();
}

/* Starts the file browser in the folder last used (DIR_STATE), or DIR on
   the card. */
static int browse(const char *title, char *dir_state, size_t dir_size, const char *dir,
                  const char *const exts[], char *path, size_t size)
{
	if (dir_state[0] == '\0')
		bmmainframe_card_path(dir_state, dir_size, dir, "");
	return osd_browse(title, dir_state, dir_size, exts, path, size);
}

/* ---- The mainframe ------------------------------------------------------------ */

static const char *state_text(void)
{
	switch (mf_state()) {
	case MF_RUNNING: return "Running";
	case MF_STOPPED:
	case MF_FAILED: return "Stopped";
	default: return mf_is_on() ? "Not IPLed" : "Off";
	}
}

/* Stopping MVS in the middle of things: asked first. */
static int may_stop(const char *title)
{
	return mf_state() != MF_RUNNING
	       || osd_confirm(title, "Is the system shut down? What it is doing now is lost.");
}

static int making;                     /* the percentage shown */

static int show_progress(int percent)
{
	char text[60];
	if (percent != making) {
		making = percent;
		snprintf(text, sizeof text, "Making the disk: %d%%", percent);
		osd_message(text, FALSE);
	}
	bmmainframe_idle();
	return !osd_closing();
}

/* Device N is a disk whose file isn't there: makes it. */
static void blank_disk(int n)
{
	static char labels[8][32];
	const char *names[9];
	const struct disk_model *models[8], *m;
	const struct mf_device *d = mf_device(n);
	char title[32], volser[7] = "", text[400];
	const char *why, *slash;
	int i, count = 0, chosen = 0;
	for (i = 0; (m = disk_model(i)) != NULL && count < 8; i++) {
		if (!mf_disk_fits(n, m))
			continue;
		snprintf(labels[count], sizeof labels[count], "%s, %u MB", m->name, disk_megabytes(m));
		names[count] = labels[count];
		models[count++] = m;
	}
	names[count] = NULL;
	if (count == 0) {
		osd_message("BMMainframe can't make a disk of this type.", TRUE);
		return;
	}
	snprintf(title, sizeof title, "%03X: Make a Blank Disk", d->address);
	slash = strrchr(d->path, '/');
	snprintf(text, sizeof text, "Make %.24s?", slash != NULL ? slash + 1 : d->path);
	if (!osd_confirm(title, text))
		return;
	if (count > 1 && (chosen = osd_choose(title, names, 0)) < 0)
		return;
	if (!osd_edit("Volume Serial Number", volser, sizeof volser, FALSE) || volser[0] == '\0')
		return;
	making = -1;
	why = bmmainframe_make_disk(n, models[chosen], volser, show_progress);
	if (osd_closing())
		return;
	if (why == NULL)
		snprintf(text, sizeof text, "The blank disk is made. A system that runs already needs it varied "
		         "online (v %03x,online), and it has to be initialized (IBCDASDI or ICKDSF) before "
		         "it can be used.", d->address);
	osd_message(why != NULL ? why : text, TRUE);
}

static void devices(void)
{
	static char left[MF_DEVICES][24], right[MF_DEVICES][44];
	static struct osd_item items[MF_DEVICES];
	int i, n, sel = 0;
	if (!mf_is_on() || mf_device_count() == 0) {
		osd_message("The mainframe is off.", TRUE);
		return;
	}
	for (;;) {
		const struct mf_device *d;
		char text[400];
		n = mf_device_count();
		for (i = 0; i < n; i++) {
			const char *slash;
			d = mf_device(i);
			slash = strrchr(d->path, '/');
			snprintf(left[i], sizeof left[i], "%03X %s", d->address, d->type);
			snprintf(right[i], sizeof right[i], "%.43s", d->missing ? "no file: make a disk"
			         : d->problem != NULL ? d->problem
			         : d->path[0] ? (slash ? slash + 1 : d->path)
			         : d->kind == MF_TAPE ? "no tape"
			         : d->kind == MF_TERMINAL && d->line >= terminals_local() ? "network"
			         : d->kind == MF_TERMINAL ? "terminal"
			         : d->kind == MF_CONSOLE ? "typewriter" : "");
			items[i] = (struct osd_item){left[i], right[i], 0, i};
		}
		i = osd_menu("Devices", items, n, &sel);
		if (i < 0)
			return;
		d = mf_device(i);
		if (d != NULL && d->missing) {
			blank_disk(i);
		} else if (d != NULL) {
			snprintf(text, sizeof text, "%03X: %s\n\n%s%s%s", d->address, d->type,
			         d->path[0] ? d->path : "", d->path[0] ? "\n\n" : "",
			         d->problem != NULL ? d->problem : "Online");
			osd_info("Device", text);
		}
		if (osd_closing())
			return;
	}
}

static void choose_ipl(void)
{
	static char names[MF_DEVICES][24];
	const char *choices[MF_DEVICES + 2];
	int i, n = 0, current = 0;
	unsigned now = (unsigned) strtoul(bmmainframe_option("ipl", "0"), NULL, 16);
	choices[n++] = "As the system says";
	for (i = 0; i < mf_device_count(); i++) {
		const struct mf_device *d = mf_device(i);
		if ((d->kind != MF_DISK
		     && ((d->kind != MF_TAPE && d->kind != MF_READER) || d->path[0] == '\0')) || !d->online)
			continue;
		if (d->address == now)
			current = n;
		snprintf(names[n], sizeof names[n], "%03X", d->address);
		choices[n] = names[n];
		n++;
	}
	choices[n] = NULL;
	i = osd_choose("IPL from", choices, current);
	if (i >= 0)
		save_setting("ipl", i == 0 ? "" : choices[i]);
}

/* Starts shutting the system down from its console, or stops that. Returns
   TRUE if it was started. */
static int shut_down(int power_off)
{
	if (shutdown_running()) {
		if (osd_confirm("Shutting Down", "Stop typing the commands for it?"))
			bmmainframe_stop_shut_down();
		return FALSE;
	}
	if (!osd_confirm("Shut Down the System", "Log off first. The commands for MVS are typed on "
	                 "the console, which takes a few minutes."))
		return FALSE;
	if (bmmainframe_shut_down(power_off) == 0)
		return TRUE;
	osd_message("There is no console, or nothing runs.", TRUE);
	return FALSE;
}

/* Returns TRUE if the mainframe was started again. */
static int system_menu(void)
{
	enum { M_IPL, M_DOWN, M_CHOOSE, M_FROM, M_AUTO, M_DATE, M_DEVICES, M_INTERRUPT, M_RESTART };
	static const char *const cnf_exts[] = {"cnf", "conf", NULL};
	int sel = 0;
	for (;;) {
		char from[8], memory[40], path[512];
		unsigned address = (unsigned) strtoul(bmmainframe_option("ipl", "0"), NULL, 16);
		struct osd_item items[] = {
			{"IPL (Load the System)", NULL, mf_is_on() ? 0 : OSD_ITEM_LABEL, M_IPL},
			{"Shut Down the System (MVS)", shutdown_running() ? "working..." : NULL,
			 mf_state() == MF_RUNNING ? 0 : OSD_ITEM_LABEL, M_DOWN},
			{"System", bmmainframe_system_name(bmmainframe_system()), OSD_ITEM_SUBMENU, M_CHOOSE},
			{"IPL from", from, OSD_ITEM_SUBMENU, M_FROM},
			{"IPL at Power On", NULL, check(setting_on("autoipl", TRUE)), M_AUTO},
			{"Date without a Network", NULL, OSD_ITEM_SUBMENU, M_DATE},
			{"Devices", NULL, OSD_ITEM_SUBMENU, M_DEVICES},
			{"Interrupt Key", NULL, mf_state() == MF_RUNNING ? 0 : OSD_ITEM_LABEL, M_INTERRUPT},
			{"Switch Off and On", NULL, 0, M_RESTART},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{memory, NULL, OSD_ITEM_LABEL, -1},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Systems are folders in the card's", NULL, OSD_ITEM_LABEL, -1},
			{"mainframe folder, each with its .cnf.", NULL, OSD_ITEM_LABEL, -1},
		};
		if (address == 0)
			address = mf_ipl_address();
		snprintf(from, sizeof from, "%03X", address);
		snprintf(memory, sizeof memory, "%s, %u MB, %d devices", state_text(), mf_memory_mb(),
		         mf_device_count());
		switch (osd_menu("Mainframe", items, sizeof items / sizeof items[0], &sel)) {
		case M_IPL:
			if (!may_stop("IPL"))
				break;
			if (bmmainframe_ipl() == 0)
				return TRUE;
			osd_message("It can't be IPLed from there.", TRUE);
			break;
		case M_DOWN:
			if (shut_down(FALSE))
				return TRUE;
			break;
		case M_CHOOSE:
			if (!browse("Choose a System (.cnf)", system_dir, sizeof system_dir, "mainframe", cnf_exts,
			            path, sizeof path) || !may_stop("Another System"))
				break;
			save_setting("system", path);
			save_setting("ipl", "");
			bmmainframe_restart_machine();
			return mf_is_on();
		case M_FROM: choose_ipl(); break;
		case M_AUTO: save_setting("autoipl", setting_on("autoipl", TRUE) ? "0" : "1"); break;
		case M_DATE: {
			char text[20];
			snprintf(text, sizeof text, "%s", bmmainframe_option("date", "2026-01-01 00:00"));
			if (osd_edit("Year-Month-Day Hour:Minute", text, sizeof text, FALSE)) {
				save_setting("date", text);
				osd_message("The mainframe starts with it at the next IPL, unless the network has "
				            "set the clock.", TRUE);
			}
			break;
		}
		case M_DEVICES: devices(); break;
		case M_INTERRUPT:
			mf_interrupt();
			return TRUE;
		case M_RESTART:
			if (!may_stop("Switch Off"))
				break;
			bmmainframe_restart_machine();
			return mf_is_on();
		default:
			return FALSE;
		}
		if (osd_closing())
			return FALSE;
	}
}

/* Returns TRUE if a job was put in. */
static int submit_job(void)
{
	static const char *const job_exts[] = {"jcl", "job", "txt", NULL};
	char path[512];
	if (!browse("Put a Job in the Card Reader", job_dir, sizeof job_dir, "jobs", job_exts,
	            path, sizeof path))
		return FALSE;
	if (bmmainframe_submit(path) == 0)
		return TRUE;
	osd_message(mf_state() == MF_RUNNING ? "The card reader can't take it: there isn't one, or it is full."
	                                     : "The mainframe isn't running.", TRUE);
	return FALSE;
}

/* ---- Tapes ---------------------------------------------------------------------- */

static void new_tape(int n)
{
	char name[7] = "", file[16], path[512];
	const char *why;
	if (!osd_edit("Volume Serial Number", name, sizeof name, FALSE) || name[0] == '\0')
		return;
	for (char *c = name; *c != '\0'; c++)
		if (*c >= 'a' && *c <= 'z')
			*c = (char) (*c - 'a' + 'A');
	bmmainframe_card_path(path, sizeof path, "", "tapes");
	mkdir(path, 0777);
	snprintf(file, sizeof file, "%s.het", name);
	bmmainframe_card_path(path, sizeof path, "tapes", file);
	why = tape_make(path, name);
	if (why != NULL) {
		osd_message(why, TRUE);
		return;
	}
	/* It is made to be written on. */
	mf_set_ring(n, TRUE);
	bmmainframe_mount(n, path);
}

/* Returns TRUE if a tape was put on. */
static int drive_menu(int n)
{
	enum { D_MOUNT, D_NEW, D_RING, D_OFF };
	static const char *const tape_exts[] = {"het", "aws", NULL};
	int sel = 0;
	for (;;) {
		const struct mf_device *d = mf_device(n);
		const char *slash = strrchr(d->path, '/');
		int on = d->path[0] != '\0';
		static char seen[MF_PATH], volser[7];
		char title[32], path[512];
		struct osd_item items[] = {
			{"Mount a Tape...", NULL, OSD_ITEM_SUBMENU, D_MOUNT},
			{"Make a New Tape...", NULL, OSD_ITEM_SUBMENU, D_NEW},
			{"Write Ring", NULL, check(d->ring), D_RING},
			{"Unmount", NULL, on ? 0 : OSD_ITEM_LABEL, D_OFF},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{on ? slash ? slash + 1 : d->path : "No tape", NULL, OSD_ITEM_LABEL, -1},
			{"Volume", volser[0] ? volser : "(none)", OSD_ITEM_LABEL, -1},
			{!on ? "" : mf_tape_writable(n) ? "It can be written on." : "It can only be read.",
			 NULL, OSD_ITEM_LABEL, -1},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Tapes can be written on with the write", NULL, OSD_ITEM_LABEL, -1},
			{"ring, from the next one mounted.", NULL, OSD_ITEM_LABEL, -1},
		};
		/* Written out first: it is read a second time for this. */
		if (strcmp(seen, d->path) != 0) {
			volser[0] = '\0';
			mf_save();
			if (on)
				tape_volser(d->path, volser);
			strcpy(seen, d->path);
		}
		items[6].value = volser[0] ? volser : "(none)";
		if (!on)
			items[6] = (struct osd_item){"", NULL, OSD_ITEM_LABEL, -1};
		snprintf(title, sizeof title, "Tape Drive %03X", d->address);
		switch (osd_menu(title, items, sizeof items / sizeof items[0], &sel)) {
		case D_MOUNT:
		case D_NEW:
			if (d->path[0] != '\0' && !osd_confirm(title, "Take off the tape that is on it?"))
				break;
			if (sel == 1) {
				new_tape(n);
				seen[0] = '\0';
				break;
			}
			if (!browse("Mount a Tape", tape_dir, sizeof tape_dir, "tapes", tape_exts, path, sizeof path))
				break;
			seen[0] = '\0';
			if (bmmainframe_mount(n, path) == 0)
				return TRUE;
			osd_message("It can't be mounted: it isn't a tape BMMainframe can read, or it is on another "
			            "drive.", TRUE);
			break;
		case D_RING: mf_set_ring(n, !d->ring); break;
		case D_OFF:
			if (osd_confirm(title, "Take the tape off? The system may be using it."))
				bmmainframe_unmount(n);
			break;
		default: return FALSE;
		}
		if (osd_closing())
			return FALSE;
	}
}

/* Returns TRUE if a tape was put on. */
static int tapes_menu(void)
{
	static char left[MF_DEVICES][16], right[MF_DEVICES][32];
	static struct osd_item items[MF_DEVICES];
	int sel = 0;
	for (;;) {
		int i, n = 0;
		for (i = 0; i < mf_device_count(); i++) {
			const struct mf_device *d = mf_device(i);
			const char *slash = strrchr(d->path, '/');
			if (d->kind != MF_TAPE || !d->online)
				continue;
			snprintf(left[n], sizeof left[n], "%03X %s", d->address, d->type);
			snprintf(right[n], sizeof right[n], "%.28s", d->path[0] == '\0' ? "no tape"
			         : slash ? slash + 1 : d->path);
			items[n] = (struct osd_item){left[n], right[n], OSD_ITEM_SUBMENU, i};
			n++;
		}
		if (n == 0) {
			osd_message("The system has no tape drives. They are in its configuration (.cnf), as "
			            "0480 3420 *", TRUE);
			return FALSE;
		}
		i = n == 1 ? items[0].id : osd_menu("Tape Drives", items, n, &sel);
		if (i < 0)
			return FALSE;
		if (drive_menu(i))
			return TRUE;
		if (osd_closing() || n == 1)
			return FALSE;
	}
}

/* ---- The terminal ------------------------------------------------------------- */

static void keys_help(void)
{
	osd_info("Keys",
	         "F1-F12        PF1-PF12\n"
	         "Shift+F1-F12  PF13-PF24\n"
	         "Alt+1, 2, 3   PA1, PA2, PA3\n"
	         "Alt+C         Clear\n"
	         "Esc           Reset\n"
	         "Shift+Enter   New line\n"
	         "End           Erase to end of field\n"
	         "Shift+End     Erase input\n"
	         "Ctrl+F1-F6    Terminal 1-6\n"
	         "Pause         Menu (or Ctrl+F12)\n"
	         "Print Screen  Screen capture\n"
	         "Shift+6       Not sign\n"
	         "Alt+4         Cent sign");
}

/* Returns TRUE if a key was sent. */
static int terminal_menu(void)
{
	enum { T_SHOW, T_COLOURS, T_CLEAR, T_PA1, T_PA2, T_KEYS };
	int sel = 0;
	for (;;) {
		static char labels[SHOWN_TERMINALS][24];
		const char *names[SHOWN_TERMINALS + 1];
		int n = bmmainframe_shown_terminal(), i;
		struct term3270 *t = terminal(n);
		for (i = 0; i < terminals_shown(); i++) {
			snprintf(labels[i], sizeof labels[i], "%d (address %03X)", i + 1, terminal_address(i));
			names[i] = labels[i];
		}
		names[i] = NULL;
		struct osd_item items[] = {
			{"Show Terminal", i ? names[n] : "(none)", i ? OSD_ITEM_SUBMENU : OSD_ITEM_LABEL, T_SHOW},
			{"Colours", bmmainframe_palette_name(bmmainframe_palette()), OSD_ITEM_SUBMENU, T_COLOURS},
			{"Send Clear", NULL, t ? 0 : OSD_ITEM_LABEL, T_CLEAR},
			{"Send PA1", NULL, t ? 0 : OSD_ITEM_LABEL, T_PA1},
			{"Send PA2", NULL, t ? 0 : OSD_ITEM_LABEL, T_PA2},
			{"Keys", NULL, OSD_ITEM_SUBMENU, T_KEYS},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Terminal 1 is usually the operator's", NULL, OSD_ITEM_LABEL, -1},
			{"console, the others are for TSO.", NULL, OSD_ITEM_LABEL, -1},
			{"Ctrl+F1 to Ctrl+F6 switch at once.", NULL, OSD_ITEM_LABEL, -1},
		};
		switch (osd_menu("Terminal", items, sizeof items / sizeof items[0], &sel)) {
		case T_SHOW:
			i = osd_choose("Show Terminal", names, n);
			if (i >= 0)
				bmmainframe_show_terminal(i);
			break;
		case T_COLOURS: {
			const char *colours[BMMAINFRAME_PALETTES + 1];
			for (i = 0; i < BMMAINFRAME_PALETTES; i++)
				colours[i] = bmmainframe_palette_name(i);
			colours[i] = NULL;
			i = osd_choose("Colours", colours, bmmainframe_palette());
			if (i >= 0)
				bmmainframe_set_palette(i);
			break;
		}
		case T_CLEAR: t3270_send_aid(t, T3270_CLEAR); return TRUE;
		case T_PA1: t3270_send_aid(t, T3270_PA1); return TRUE;
		case T_PA2: t3270_send_aid(t, T3270_PA2); return TRUE;
		case T_KEYS: keys_help(); break;
		default: return FALSE;
		}
		if (osd_closing())
			return FALSE;
	}
}

/* ---- Video -------------------------------------------------------------- */

/* The picture's height as a percentage of the screen's (the scale option):
   less for a TV that cuts off the edges (overscan). From BMCoco. */
static int screen_size(void)
{
	double scale = host_option_double("scale", 1.0);
	if (scale <= 0.1 || scale > 1.0)
		scale = 1.0;
	return (int) (scale * 100.0 + 0.5);
}

static void choose_screen_size(void)
{
	static const char *const choices[] = {
		"100%: fill the screen", "95%", "90%", "85%", "80%", NULL
	};
	static const int sizes[] = {100, 95, 90, 85, 80};
	int size = screen_size(), current = 0, k, i;
	char text[16];
	for (k = 1; k < 5; k++) {
		int d = sizes[k] - size, best = sizes[current] - size;
		if ((d < 0 ? -d : d) < (best < 0 ? -best : best))
			current = k;
	}
	i = osd_choose("Screen Size", choices, current);
	if (i < 0)
		return;
	snprintf(text, sizeof text, "%d.%02d", sizes[i] / 100, sizes[i] % 100);
	save_setting("scale", text);
	bmmainframe_video_settings_changed();
}

static void video_menu(void)
{
	enum { V_SIZE, V_RESOLUTION, V_SHADER, V_CURVATURE, V_SMOOTH,
	       V_ACTIVITY };
	/* The Pi 5 only: its firmware ignores hdmi_mode (from BMA800XL). */
	static const char *const resolutions[] = {"auto", "1920x1080", "1280x720", NULL};
	static const char *const resolution_names[] = {"Auto", "1920x1080", "1280x720", NULL};
	int sel = 0;
	for (;;) {
		const char *res = host_option("resolution", "auto");
		int res_index = 0, n_items, k;
		char size_text[8];
		snprintf(size_text, sizeof size_text, "%d%%", screen_size());
		for (k = 0; resolutions[k] != NULL; k++)
			if (strcmp(res, resolutions[k]) == 0)
				res_index = k;
		struct osd_item items[] = {
			{"Screen Size", size_text, OSD_ITEM_SUBMENU, V_SIZE},
			{"Resolution", resolution_names[res_index], OSD_ITEM_SUBMENU, V_RESOLUTION},
			{"CRT Effect (reboot)", NULL, check(setting_on("crt_shader", FALSE)), V_SHADER},
			{"CRT Curvature (reboot)", NULL, check(setting_on("crt_curvature", FALSE)), V_CURVATURE},
			{"Smooth Scaling (reboot)", NULL, check(setting_on("smooth", TRUE)), V_SMOOTH},
			{"Show Disk Activity", NULL, check(bmmainframe_disk_activity()), V_ACTIVITY},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"If your TV cuts off the edges, make", NULL, OSD_ITEM_LABEL, -1},
			{"the Screen Size smaller.", NULL, OSD_ITEM_LABEL, -1},
		};
		int chosen, i;
		n_items = sizeof(items) / sizeof(items[0]);
		if (!host_display_resolution_choice()) {
			/* Resolution is only for the Pi 5 (with video_driver=kms). */
			for (k = 1; k < n_items - 1; k++)
				items[k] = items[k + 1];
			n_items--;
		}
		chosen = osd_menu("Video", items, n_items, &sel);
		switch (chosen) {
		case V_SIZE:
			choose_screen_size();
			break;
		case V_ACTIVITY:
			save_setting("disk_activity", bmmainframe_disk_activity() ? "0" : "1");
			bmmainframe_set_disk_activity(!bmmainframe_disk_activity());
			break;
		case V_RESOLUTION:
			i = osd_choose("Resolution", resolution_names, res_index);
			if (i >= 0 && i != res_index) {
				save_setting("resolution", resolutions[i]);
				bmmainframe_display_mode_changed();
			}
			break;
		case V_CURVATURE:
			save_setting("crt_curvature", setting_on("crt_curvature", FALSE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case V_SHADER:
			save_setting("crt_shader", setting_on("crt_shader", FALSE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case V_SMOOTH:
			save_setting("smooth", setting_on("smooth", TRUE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		default:
			return;
		}
	}
}

/* ---- Sound ---------------------------------------------------------------- */

static void sound_menu(void)
{
	enum { S_VOLUME, S_OUTPUT };
	static const char *const volumes[] = {
		"100%", "90%", "80%", "70%", "60%", "50%", "40%", "30%", "20%", "10%", "Off", NULL
	};
	static const char *const outputs[] = {"auto", "hdmi", "analog"};
	static const char *const output_names[] = {"Automatic", "HDMI", "Headphone jack", NULL};
	int sel = 0;
	for (;;) {
		const char *out = host_option("audio_out", "auto");
		int out_index = strcmp(out, "hdmi") == 0 ? 1
		                : strcmp(out, "analog") == 0 || strcmp(out, "headphones") == 0 ? 2 : 0;
		char volume[8];
		struct osd_item items[] = {
			{"Volume", volume, OSD_ITEM_SUBMENU, S_VOLUME},
			{"Output (reboot)", output_names[out_index], OSD_ITEM_SUBMENU, S_OUTPUT},
		};
		int chosen, i;
		if (bmmainframe_volume() == 0)
			snprintf(volume, sizeof volume, "Off");
		else
			snprintf(volume, sizeof volume, "%d%%", bmmainframe_volume());
		chosen = osd_menu("Sound", items, sizeof(items) / sizeof(items[0]), &sel);
		if (chosen == S_VOLUME) {
			i = osd_choose("Volume", volumes, (100 - bmmainframe_volume() + 5) / 10);
			if (i >= 0)
				bmmainframe_set_volume(100 - i * 10);
			continue;
		}
		if (chosen != S_OUTPUT)
			return;
		i = osd_choose("Sound Output", output_names, out_index);
		if (i >= 0 && i != out_index) {
			save_setting("audio_out", outputs[i]);
			reboot_needed = TRUE;
		}
	}
}

/* ---- Network --------------------------------------------------------------- */

/* The Wi-Fi network: its name, and its password (8 to 63 characters,
   written in quotes) or a key worked out from it (64 hex digits, written
   as they are: wifi_psk_raw), as wpa_supplicant.conf has them. From
   BMCoco and BMApple2. */
static char wifi_ssid[33], wifi_psk[65], wifi_country[3];
static int wifi_psk_raw;

static void wpa_path(char *path, size_t size)
{
	const char *root = bmmainframe_sd_root();
	size_t len = strlen(root);
	snprintf(path, size, "%s%s%s", root, len > 0 && root[len - 1] == '/' ? "" : "/", WPA_CONFIG);
}

/* A value from wpa_supplicant.conf: in quotes up to the last one on the
   line, as wpa_supplicant reads it (so a password may have a " in it), or
   up to the end of the line. Returns whether it was in quotes. */
static int copy_quoted(char *dst, size_t size, const char *src)
{
	const char *end = src + strcspn(src, "\r\n");
	int quoted = FALSE;
	if (*src == '"') {
		const char *last;
		src++;
		for (last = end; last > src && last[-1] != '"'; last--)
			;
		if (last > src) {
			end = last - 1;
			quoted = TRUE;
		}
	} else {
		while (end > src && (end[-1] == ' ' || end[-1] == '\t'))
			end--;
	}
	if ((size_t) (end - src) >= size)
		end = src + size - 1;
	memcpy(dst, src, end - src);
	dst[end - src] = '\0';
	return quoted;
}

static void read_wifi_config(void)
{
	char path[256], line[160];
	FILE *f;
	wifi_ssid[0] = wifi_psk[0] = '\0';
	wifi_psk_raw = FALSE;
	strcpy(wifi_country, "US");
	wpa_path(path, sizeof(path));
	f = fopen(path, "r");
	if (f == NULL)
		return;
	while (fgets(line, sizeof(line), f) != NULL) {
		char *p = line + strspn(line, " \t");
		if (strncmp(p, "country=", 8) == 0)
			copy_quoted(wifi_country, sizeof(wifi_country), p + 8);
		else if (strncmp(p, "ssid=", 5) == 0 && wifi_ssid[0] == '\0')
			copy_quoted(wifi_ssid, sizeof(wifi_ssid), p + 5);
		else if (strncmp(p, "psk=", 4) == 0 && wifi_psk[0] == '\0')
			wifi_psk_raw = !copy_quoted(wifi_psk, sizeof(wifi_psk), p + 4);
	}
	fclose(f);
}

static int write_wifi_config(void)
{
	char path[256];
	FILE *f;
	wpa_path(path, sizeof(path));
	f = fopen(path, "w");
	if (f == NULL)
		return FALSE;
	fprintf(f, "country=%s\n\nnetwork={\n\tssid=\"%s\"\n", wifi_country, wifi_ssid);
	if (wifi_psk[0] != '\0' && wifi_psk_raw)
		fprintf(f, "\tpsk=%s\n\tkey_mgmt=WPA-PSK\n", wifi_psk);
	else if (wifi_psk[0] != '\0')
		fprintf(f, "\tpsk=\"%s\"\n\tkey_mgmt=WPA-PSK\n", wifi_psk);
	else
		fprintf(f, "\tkey_mgmt=NONE\n");
	fprintf(f, "}\n");
	return fclose(f) == 0;
}

static void edit_wifi(const char *title, char *value, size_t size, int secret)
{
	char text[64];
	snprintf(text, sizeof(text), "%s", value);
	if (osd_edit(title, text, size < sizeof(text) ? size : sizeof(text), secret)) {
		snprintf(value, size, "%s", text);
		if (value == wifi_psk)
			wifi_psk_raw = FALSE;     /* typed: a password */
		if (write_wifi_config())
			reboot_needed = TRUE;
		else
			osd_message("Cannot write " WPA_CONFIG, TRUE);
	}
}

static int compare_signal(const void *a, const void *b)
{
	return ((const struct host_wifi_ap *) b)->signal - ((const struct host_wifi_ap *) a)->signal;
}

/* Returns 1 if a network was chosen, 2 if it also needs a password. */
static int scan_wifi(void)
{
	enum { MAX_APS = 20 };
	static struct host_wifi_ap aps[MAX_APS];
	static char signal[MAX_APS][16];
	struct osd_item items[MAX_APS];
	int n, i, sel = 0, chosen;

	osd_message("Scanning for Wi-Fi networks...", FALSE);
	n = host_wifi_scan(aps, MAX_APS);
	if (n < 0) {
		if (osd_confirm("Wi-Fi is Off", "Switch to Wi-Fi and reboot?")) {
			save_setting("network", "wifi");
			power(0);
		}
		return 0;
	}
	if (n == 0) {
		osd_message("No Wi-Fi networks found.", TRUE);
		return 0;
	}
	qsort(aps, n, sizeof(aps[0]), compare_signal);
	for (i = 0; i < n; i++) {
		snprintf(signal[i], sizeof(signal[i]), "%s%d", aps[i].secure ? "* " : "", aps[i].signal);
		items[i] = (struct osd_item){aps[i].ssid, signal[i], 0, i};
	}
	chosen = osd_menu("Choose a Wi-Fi Network", items, n, &sel);
	if (chosen < 0)
		return 0;
	if (!aps[chosen].secure || strcmp(wifi_ssid, aps[chosen].ssid) != 0) {
		wifi_psk[0] = '\0';
		wifi_psk_raw = FALSE;
	}
	snprintf(wifi_ssid, sizeof(wifi_ssid), "%s", aps[chosen].ssid);
	if (!write_wifi_config()) {
		osd_message("Cannot write " WPA_CONFIG, TRUE);
		return 0;
	}
	save_setting("network", "wifi");
	reboot_needed = TRUE;
	return aps[chosen].secure && wifi_psk[0] == '\0' ? 2 : 1;
}

/* The network clock's line in the Network menu (from BMA800XL). */
static char clock_text[40];
static double next_clock_check;

static int clock_changed(void)
{
	char text[sizeof clock_text];
	enum host_clock_state state;
	unsigned retry;
	int minute;
	if (host_time() < next_clock_check)
		return FALSE;
	next_clock_check = host_time() + 0.5;
	state = host_clock_status(&minute, &retry);
	if (minute >= 0)
		snprintf(text, sizeof text, "%02d:%02d%s", minute / 60, minute % 60,
		         state == HOST_CLOCK_SYNCING ? " (syncing...)" : "");
	else if (state == HOST_CLOCK_SYNCING)
		strcpy(text, "Syncing...");
	else if (state == HOST_CLOCK_IDLE && retry > 0)
		snprintf(text, sizeof text, "Not set (retry in %u min)", (retry + 59) / 60);
	else
		strcpy(text, "Not set");
	if (strcmp(text, clock_text) == 0)
		return FALSE;
	strcpy(clock_text, text);
	return TRUE;
}

static void sync_clock(void)
{
	unsigned retry;
	int minute;
	switch (host_clock_status(&minute, &retry)) {
	case HOST_CLOCK_IDLE: host_clock_sync(); break;
	case HOST_CLOCK_OFF: osd_message("Networking is off.", TRUE); break;
	case HOST_CLOCK_WAITING: osd_message("Waiting for the network.", TRUE); break;
	case HOST_CLOCK_SYNCING: break;   /* the menu says so */
	}
}

static void network_menu(void)
{
	enum { N_DEVICE, N_SCAN, N_SSID, N_PASSWORD, N_COUNTRY, N_WEBUI, N_PIN, N_TIMEZONE,
	       N_SYNC, N_TN3270, N_TN3270_PORT, N_TCPIP, N_CARDPORT, N_CONSOLE, N_REBOOT };
	static const char *const devices[] = {"off", "ethernet", "wifi", NULL};
	static const char *const device_names[] = {"Off", "Ethernet", "Wi-Fi", NULL};
	int sel = 2;
	for (;;) {
		char status[64], tz[16], port[8], users[16], console[24];
		const char *net = host_option("network", "off");
		const char *pin = host_option("webui_pin", "");
		int device = strcmp(net, "ethernet") == 0 ? 1 : strcmp(net, "wifi") == 0 ? 2 : 0;
		int minutes = host_option_int("timezone", 0);
		int chosen, i, tn3270 = setting_on("tn3270", TRUE);

		snprintf(port, sizeof port, "%d", host_option_int("tn3270_port", 3270));
		snprintf(users, sizeof users, "%d connected", terminals_remote());
		if (netconsole_connections() > 0)
			snprintf(console, sizeof console, "%d connected", netconsole_connections());
		else
			snprintf(console, sizeof console, "%d", host_option_int("console_port", NETCONSOLE_PORT));
		read_wifi_config();
		host_network_status(status, sizeof(status));
		if (minutes == 0)
			strcpy(tz, "UTC");
		else
			snprintf(tz, sizeof(tz), "UTC%+d", minutes / 60);
		{
			struct osd_item items[] = {
				{status, NULL, OSD_ITEM_LABEL, -1},
				{"", NULL, OSD_ITEM_LABEL, -1},
				{"Network", device_names[device], OSD_ITEM_SUBMENU, N_DEVICE},
				{"Scan for Wi-Fi Networks", NULL, OSD_ITEM_SUBMENU, N_SCAN},
				{"Wi-Fi Network", wifi_ssid[0] ? wifi_ssid : "(none)", OSD_ITEM_SUBMENU, N_SSID},
				{"Wi-Fi Password", wifi_psk[0] ? "********" : "(none)", OSD_ITEM_SUBMENU, N_PASSWORD},
				{"Wi-Fi Country", wifi_country, OSD_ITEM_SUBMENU, N_COUNTRY},
				{"Web UI", NULL, check(setting_on("webui", TRUE)), N_WEBUI},
				{"Web UI PIN", pin[0] ? pin : "(none)", OSD_ITEM_SUBMENU, N_PIN},
				{"Time Zone", tz, OSD_ITEM_SUBMENU, N_TIMEZONE},
				{"Sync Time Now", clock_text, 0, N_SYNC},
				{"3270 Terminals", tn3270 && terminals_remote() ? users : NULL, check(tn3270), N_TN3270},
				{"3270 Port", port, OSD_ITEM_SUBMENU, N_TN3270_PORT},
				{"TCP/IP for Programs", NULL, check(setting_on("tcpip", TRUE)), N_TCPIP},
				{"Jobs over the Network", NULL, check(setting_on("cardport", TRUE)), N_CARDPORT},
				{"Console over the Network", setting_on("console", FALSE) ? console : NULL,
				 check(setting_on("console", FALSE)), N_CONSOLE},
				{"", NULL, OSD_ITEM_LABEL, -1},
				{"Changes apply after a reboot.", NULL, OSD_ITEM_LABEL, -1},
				{"Reboot Now", NULL, 0, N_REBOOT},
			};
			next_clock_check = 0.0;
			clock_changed();
			osd_menu_watch(clock_changed);
			chosen = osd_menu("Network", items, sizeof(items) / sizeof(items[0]), &sel);
			osd_menu_watch(NULL);
		}
		switch (chosen) {
		case N_DEVICE:
			i = osd_choose("Network", device_names, device);
			if (i >= 0 && i != device) {
				save_setting("network", devices[i]);
				reboot_needed = TRUE;
			}
			break;
		case N_SCAN:
			if (scan_wifi() == 2) {
				wifi_psk[0] = '\0';
				edit_wifi("Wi-Fi Password", wifi_psk, sizeof(wifi_psk), TRUE);
			}
			break;
		case N_SSID:
			edit_wifi("Wi-Fi Network Name", wifi_ssid, sizeof(wifi_ssid), FALSE);
			break;
		case N_PASSWORD:
			wifi_psk[0] = '\0';
			edit_wifi("Wi-Fi Password (blank: none)", wifi_psk, sizeof(wifi_psk), TRUE);
			break;
		case N_COUNTRY:
			edit_wifi("Two Letter Country Code", wifi_country, sizeof(wifi_country), FALSE);
			break;
		case N_WEBUI:
			save_setting("webui", setting_on("webui", TRUE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case N_PIN: {
			char text[9];
			snprintf(text, sizeof(text), "%s", pin);
			if (osd_edit("Web UI PIN (blank: none)", text, sizeof(text), FALSE)) {
				save_setting("webui_pin", text);
				reboot_needed = TRUE;
			}
			break;
		}
		case N_TIMEZONE: {
			static char labels[27][8];
			static const char *zones[28];
			int h, current = 12;
			for (h = -12; h <= 14; h++) {
				if (h == 0)
					strcpy(labels[h + 12], "UTC");
				else
					snprintf(labels[h + 12], sizeof(labels[0]), "UTC%+d", h);
				zones[h + 12] = labels[h + 12];
				if (h * 60 == minutes)
					current = h + 12;
			}
			zones[27] = NULL;
			h = osd_choose("Time Zone", zones, current);
			if (h >= 0 && h != current) {
				save_setting_int("timezone", (h - 12) * 60);
				reboot_needed = TRUE;
			}
			break;
		}
		case N_SYNC:
			sync_clock();
			break;
		case N_TN3270:
			save_setting("tn3270", tn3270 ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case N_TCPIP:
			save_setting("tcpip", setting_on("tcpip", TRUE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case N_CARDPORT:
			save_setting("cardport", setting_on("cardport", TRUE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case N_CONSOLE:
			if (!setting_on("console", FALSE)
			    && !osd_confirm("Console over the Network",
			                    "The operator's console has no password. Everyone on "
			                    "your network could give commands there, and shut the "
			                    "system down. Switch it on?"))
				break;
			save_setting("console", setting_on("console", FALSE) ? "0" : "1");
			reboot_needed = TRUE;
			break;
		case N_TN3270_PORT: {
			char text[8];
			snprintf(text, sizeof text, "%s", port);
			if (osd_edit("Port for 3270 Terminals", text, sizeof text, FALSE)
			    && atoi(text) > 0 && atoi(text) < 65536) {
				save_setting("tn3270_port", text);
				reboot_needed = TRUE;
			}
			break;
		}
		case N_REBOOT:
			power(0);
			return;
		default:
			return;
		}
	}
}

/* ---- Information ----------------------------------------------------------- */

static void about(void)
{
	char text[900], status[64];
	int w, h;
	host_display_size(&w, &h);
	host_network_status(status, sizeof(status));
	snprintf(text, sizeof(text),
	         "BMMainframe " BMMAINFRAME_VERSION "\n"
	         "Bare metal IBM System/370 emulator for the\nRaspberry Pi.\n\n"
	         "Emulation: the IBM 360/370 simulator by Richard\n"
	         "Cornwell, for SIMH. Font: x3270's. Based on BMAdam,\n"
	         "BMTRS80, BMTI994A, BMAtariST, BMApple2, BMCoco,\n"
	         "BMA800XL and BMC64.\n\n"
	         "System: %s (%s)\n"
	         "CPU: %.1f MIPS, %d%% busy\n"
	         "Display: %dx%d\n"
	         "Network: %s",
	         bmmainframe_system_name(bmmainframe_system()), state_text(), bmmainframe_mips(),
	         bmmainframe_cpu_busy(), w, h, status);
	osd_info("About BMMainframe", text);
}

static void offer_reboot(void)
{
	if (osd_confirm("Reboot?", "Settings changed that need a reboot."))
		power(0);
}

/* ---- Profiles -------------------------------------------------------------- */

/* Chooses a profile: with OTHERS, not Main nor the one running (those can't
   be deleted). Returns FALSE for none. */
static int choose_profile(const char *title, int others, struct bmmainframe_profile *chosen)
{
	static struct bmmainframe_profile list[PROFILES_MAX];
	struct osd_item items[PROFILES_MAX];
	const char *running = bmmainframe_profile_running()->id;
	int n_all = bmmainframe_profiles_list(list), n = 0, sel = 0, i;
	for (i = 0; i < n_all; i++) {
		int is_running = strcmp(list[i].id, running) == 0;
		if (others && (is_running || strcmp(list[i].id, PROFILE_MAIN) == 0))
			continue;
		if (is_running)
			sel = n;
		items[n++] = (struct osd_item){list[i].name, is_running ? "running" : NULL, 0, i};
	}
	i = osd_menu(title, items, n, &sel);
	if (i < 0)
		return FALSE;
	*chosen = list[i];
	return TRUE;
}

/* Returns TRUE if the machine was started again as another profile. */
static int profiles_menu(void)
{
	enum { P_SWITCH, P_NEW, P_RENAME, P_DELETE };
	int sel = 0;
	for (;;) {
		static struct bmmainframe_profile list[PROFILES_MAX];
		const struct bmmainframe_profile *running = bmmainframe_profile_running();
		int is_main = strcmp(running->id, PROFILE_MAIN) == 0;
		int can_delete = bmmainframe_profiles_list(list) > (is_main ? 1 : 2);
		struct osd_item items[] = {
			{"Switch to", running->name, OSD_ITEM_SUBMENU, P_SWITCH},
			{"New from the Settings Now", NULL, OSD_ITEM_SUBMENU, P_NEW},
			{"Rename This Profile", NULL, is_main ? OSD_ITEM_LABEL : OSD_ITEM_SUBMENU, P_RENAME},
			{"Delete a Profile", NULL, can_delete ? OSD_ITEM_SUBMENU : OSD_ITEM_LABEL, P_DELETE},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Each has a system, how it is IPLed and", NULL, OSD_ITEM_LABEL, -1},
			{"the terminal's colours. The rest is", NULL, OSD_ITEM_LABEL, -1},
			{"the same in all. Switching IPLs: shut", NULL, OSD_ITEM_LABEL, -1},
			{"the system down first.", NULL, OSD_ITEM_LABEL, -1},
		};
		struct bmmainframe_profile p;
		char name[PROFILE_NAME_MAX + 1], text[80], why[160];
		int ok = TRUE;
		switch (osd_menu("Profiles", items, sizeof items / sizeof items[0], &sel)) {
		case P_SWITCH:
			if (!choose_profile("Switch to", FALSE, &p) || strcmp(p.id, running->id) == 0)
				break;
			ok = bmmainframe_profile_switch(p.id, why, sizeof why);
			if (ok)
				return TRUE;
			break;
		case P_NEW:
			name[0] = '\0';
			if (osd_edit("Name of the New Profile", name, sizeof name, FALSE) && name[0]) {
				ok = bmmainframe_profile_create(name, why, sizeof why);
				if (ok) {
					snprintf(text, sizeof text, "Now running as %s.", name);
					osd_message(text, TRUE);
				}
			}
			break;
		case P_RENAME:
			snprintf(name, sizeof name, "%s", running->name);
			if (osd_edit("Profile Name", name, sizeof name, FALSE) && name[0])
				ok = bmmainframe_profile_rename(running->id, name, why, sizeof why);
			break;
		case P_DELETE:
			if (!choose_profile("Delete a Profile", TRUE, &p))
				break;
			snprintf(text, sizeof text, "%s: its files are kept.", p.name);
			if (osd_confirm("Delete Profile?", text))
				ok = bmmainframe_profile_delete(p.id, why, sizeof why);
			break;
		default:
			return FALSE;
		}
		if (!ok)
			osd_message(why, TRUE);
		if (osd_closing())
			return FALSE;
	}
}

/* ---- Main menu ---------------------------------------------------------------- */

void bmmainframe_menu(void)
{
	enum { M_JOB, M_TAPES, M_SYSTEM, M_TERMINAL, M_PROFILES, M_VIDEO, M_SOUND, M_NETWORK, M_ABOUT,
	       M_REBOOT, M_OFF };
	static int sel = 0;
	char title[48], speed[48];

	snprintf(title, sizeof(title), "BMMainframe %s", BMMAINFRAME_VERSION);
	reboot_needed = FALSE;
	osd_open();
	for (;;) {
		struct osd_item items[] = {
			{"Put a Job in the Card Reader...", NULL, OSD_ITEM_SUBMENU, M_JOB},
			{"Tape Drives", NULL, OSD_ITEM_SUBMENU, M_TAPES},
			{"Mainframe", bmmainframe_system_name(bmmainframe_system()), OSD_ITEM_SUBMENU, M_SYSTEM},
			{"Terminal and Keys", NULL, OSD_ITEM_SUBMENU, M_TERMINAL},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Profiles", bmmainframe_profile_running()->name, OSD_ITEM_SUBMENU, M_PROFILES},
			{"Video", NULL, OSD_ITEM_SUBMENU, M_VIDEO},
			{"Sound", NULL, OSD_ITEM_SUBMENU, M_SOUND},
			{"Network", NULL, OSD_ITEM_SUBMENU, M_NETWORK},
			{"About", NULL, OSD_ITEM_SUBMENU, M_ABOUT},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{"Reboot", NULL, 0, M_REBOOT},
			{"Shut Down", NULL, 0, M_OFF},
			{"", NULL, OSD_ITEM_LABEL, -1},
			{speed, NULL, OSD_ITEM_LABEL, -1},
		};
		int leave = FALSE;
		snprintf(speed, sizeof speed, "%s: %.1f MIPS, %d%% busy.", state_text(), bmmainframe_mips(),
		         bmmainframe_cpu_busy());
		switch (osd_menu(title, items, sizeof(items) / sizeof(items[0]), &sel)) {
		case M_JOB: leave = submit_job(); break;
		case M_TAPES: leave = tapes_menu(); break;
		case M_SYSTEM: leave = system_menu(); break;
		case M_TERMINAL: leave = terminal_menu(); break;
		case M_PROFILES: leave = profiles_menu(); break;
		case M_VIDEO: video_menu(); break;
		case M_SOUND: sound_menu(); break;
		case M_NETWORK: network_menu(); break;
		case M_ABOUT: about(); break;
		case M_REBOOT:
			if (mf_state() == MF_RUNNING ? may_stop("Reboot") : osd_confirm("Reboot", "Reboot BMMainframe?"))
				power(0);
			break;
		case M_OFF:
			if (mf_state() == MF_RUNNING) {
				static const char *const ways[] = {"Shut MVS Down, then Power Off", "Power Off Now", NULL};
				int way = osd_choose("Shut Down", ways, 0);
				if (way == 0)
					leave = shut_down(TRUE);
				else if (way == 1 && may_stop("Power Off"))
					power(1);
			} else if (osd_confirm("Shut Down", "Shut down? It's then safe to switch off.")) {
				power(1);
			}
			break;
		default:
			leave = TRUE;
			break;
		}
		if (leave || osd_closing() || bmmainframe_pending_requests())
			break;
	}
	if (reboot_needed && !osd_closing())
		offer_reboot();
	osd_close();
}
