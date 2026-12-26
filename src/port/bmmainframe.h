/*
 * bmmainframe.h - shared declarations for BMMainframe's front end.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
 * Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_PORT_H_
#define BMMAINFRAME_PORT_H_

#include <stddef.h>
#include <stdint.h>

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* USB HID usage codes (keyboard page) that BMMainframe itself uses. */
enum {
	USAGE_A = 0x04, USAGE_Z = 0x1d, USAGE_1 = 0x1e, USAGE_0 = 0x27,
	USAGE_RETURN = 0x28, USAGE_ESCAPE = 0x29, USAGE_BACKSPACE = 0x2a,
	USAGE_TAB = 0x2b, USAGE_SPACE = 0x2c, USAGE_MINUS = 0x2d, USAGE_EQUALS = 0x2e,
	USAGE_SLASH = 0x38,
	USAGE_CAPS_LOCK = 0x39,
	USAGE_F1 = 0x3a, USAGE_F4 = 0x3d, USAGE_F6 = 0x3f, USAGE_F7 = 0x40, USAGE_F8 = 0x41,
	USAGE_F9 = 0x42, USAGE_F10 = 0x43, USAGE_F11 = 0x44, USAGE_F12 = 0x45,
	USAGE_PRINT_SCREEN = 0x46, USAGE_SCROLL_LOCK = 0x47,
	USAGE_PAUSE = 0x48, USAGE_INSERT = 0x49, USAGE_HOME = 0x4a, USAGE_PAGEUP = 0x4b,
	USAGE_DELETE = 0x4c, USAGE_END = 0x4d, USAGE_PAGEDOWN = 0x4e,
	USAGE_RIGHT = 0x4f, USAGE_LEFT = 0x50, USAGE_DOWN = 0x51, USAGE_UP = 0x52,
	USAGE_KP_DIVIDE = 0x54, USAGE_KP_MULTIPLY = 0x55, USAGE_KP_MINUS = 0x56,
	USAGE_KP_PLUS = 0x57, USAGE_KP_ENTER = 0x58, USAGE_KP_1 = 0x59, USAGE_KP_0 = 0x62,
	USAGE_KP_PERIOD = 0x63, USAGE_POWER = 0x66,
	USAGE_LCTRL = 0xe0, USAGE_LSHIFT = 0xe1, USAGE_LALT = 0xe2, USAGE_LGUI = 0xe3,
	USAGE_RCTRL = 0xe4, USAGE_RSHIFT = 0xe5, USAGE_RALT = 0xe6, USAGE_RGUI = 0xe7
};

/* Pause opens the menu, and Ctrl+F12: F12 alone, the other BM emulators' key,
   is the terminal's PF12 (input.c). */
#define KEY_MENU   USAGE_PAUSE

/* ---- platform.c --------------------------------------------------------- */

void bmmainframe_main(void);
const char *bmmainframe_sd_root(void);
/* PATH in the card's DIR folder ("" for the root). */
void bmmainframe_card_path(char *path, unsigned size, const char *dir, const char *name);
/* The frame buffer shown on the display (RGB565), for the on-screen
   display. */
uint16_t *bmmainframe_framebuffer(int *pitch_px);
/* Shows the on-screen display's 640x460 area (TRUE) or the emulator's
   picture (FALSE). */
void bmmainframe_osd_view(int on);
/* Called while a menu waits: runs the mainframe and network requests, and
   keeps the sound fed. */
void bmmainframe_idle(void);
void bmmainframe_video_settings_changed(void);
/* The display's resolution setting changed (the Pi 5). */
void bmmainframe_display_mode_changed(void);
/* Reboot or power off, closing files first. */
void bmmainframe_request_power(int power_off);
/* Web UI requests waiting to be done; menus close for them. */
int bmmainframe_pending_requests(void);
/* The machine emulated: "IBM System/370". */
const char *bmmainframe_machine_text(void);
/* What it waits for before its IPL, or that it is being shut down, or "". */
const char *bmmainframe_status_text(void);
/* The configuration file of the system to run (system=, or the first in the
   card's mainframe folder), or ""; and the name of one, for people. */
const char *bmmainframe_system(void);
const char *bmmainframe_system_name(const char *config);
/* Millions of instructions a second while it works, and how much of the last
   second it worked, in percent. */
double bmmainframe_mips(void);
int bmmainframe_cpu_busy(void);
/* Whether the status line shows the disks' light (disk_activity), and
   whether it is lit. */
int bmmainframe_disk_activity(void);
void bmmainframe_set_disk_activity(int on);
int bmmainframe_disk_light(void);

/* The system changed: the mainframe is switched off, and on with it. */
void bmmainframe_restart_machine(void);
/* Another profile runs (profiles.c). */
void bmmainframe_profile_changed(void);
/* Loads the operating system. Returns 0, or -1. */
int bmmainframe_ipl(void);
/* Puts a job (a text file) in the card reader, and says so. Returns 0 or -1. */
int bmmainframe_submit(const char *path);
/* Puts a tape (.aws, .het) on device N, or with N -1 on the first empty drive,
   and says so. Returns 0 or -1. */
int bmmainframe_mount(int n, const char *path);
/* Takes the tape off device N. */
void bmmainframe_unmount(int n);
/* Makes the blank disk of device N (mf_make_disk), and says so. Returns NULL, or
   why it can't. */
struct disk_model;
const char *bmmainframe_make_disk(int n, const struct disk_model *m, const char *volser,
                                  int (*progress)(int percent));
/* Shuts the operating system down from its console, and then the Pi with
   POWER_OFF; or stops doing that. Returns 0, or -1 if it can't. */
int bmmainframe_shut_down(int power_off);
void bmmainframe_stop_shut_down(void);
/* The updater (src/update/) takes the screen, all 640x480 of it, or gives it
   back. */
void bmmainframe_updating(int on);

/* usbsticks.c: the USB sticks as the folders USB:, USB2: and USB3: in the
   card's top folder. bmmainframe_usb_path() writes the stick's own path for
   one in those folders ("/USB:/x.jcl" is "USB:/x.jcl") and returns the
   stick (0-2), or -1 for a path that isn't in them;
   bmmainframe_usb_stick_of() is the stick a file's path is on, or -1;
   bmmainframe_usb_is_card_root() is whether a folder is the card's top one;
   bmmainframe_usb_folder(i) the folder of the i-th stick plugged in, or NULL.
   bmmainframe_check_usb_sticks(), once a second, switches the mainframe off if
   its system was on a stick pulled out. */
int bmmainframe_usb_path(const char *path, char *out, size_t size);
int bmmainframe_usb_stick_of(const char *path);
int bmmainframe_usb_is_card_root(const char *path);
const char *bmmainframe_usb_folder(int i);
void bmmainframe_check_usb_sticks(void);
/* Settings in bmmainframe.cfg (the running profile's, for the machine's own). */
int bmmainframe_setting_on(const char *name, int default_value);
/* Whether a setting's text (NULL or "" for none) is on. */
int bmmainframe_text_on(const char *value, int default_value);
void bmmainframe_save_setting(const char *name, const char *value);

/* ---- audio.c ---------------------------------------------------------------- */

/* Opens the sound output; returns the rate in use (0 for none). */
unsigned bmmainframe_sound_open(void);
/* Keeps the output fed: with silence, or the alarm once it was rung. */
void bmmainframe_feed_sound(void);
void bmmainframe_beep(void);
/* The sound volume, 0-100 (kept in bmmainframe.cfg). */
int bmmainframe_volume(void);
void bmmainframe_set_volume(int volume);

/* ---- screen.c ---------------------------------------------------------------- */

/* The frame buffer's size, which is the picture's. */
#define BMMAINFRAME_FB_W 720
#define BMMAINFRAME_FB_H 480
#define BMMAINFRAME_PICTURE_W BMMAINFRAME_FB_W
#define BMMAINFRAME_PICTURE_H BMMAINFRAME_FB_H

/* Sets up the frame buffer: RGB565, BMMAINFRAME_FB_W x BMMAINFRAME_FB_H. */
void bmmainframe_screen_init(uint16_t *pixels, int pitch_px);
/* Draws the terminal shown, where it changed (or all of it: FORCE). Returns
   TRUE if anything was drawn. */
int bmmainframe_screen_copy(int force);
/* The picture's size, and the display's aspect ratio for it. */
void bmmainframe_screen_view(int *w, int *h, double *aspect);
/* The notification was drawn over the bottom of the picture. */
void bmmainframe_screen_dirty_bottom(void);
/* The picture, with nothing drawn over it, for screen captures: line Y as
   numbers 0-15, and the colours those stand for. */
int bmmainframe_screen_line(int y, uint8_t line[BMMAINFRAME_PICTURE_W]);
void bmmainframe_screen_palette(uint8_t rgb[16][3]);
/* Which of the terminals is shown, from 0. */
int bmmainframe_shown_terminal(void);
void bmmainframe_show_terminal(int n);
/* The colours (palette=). */
#define BMMAINFRAME_PALETTES 4
int bmmainframe_palette(void);
void bmmainframe_set_palette(int palette);
const char *bmmainframe_palette_name(int palette);
/* Reads palette= again. */
void bmmainframe_reload_palette(void);

/* ---- input.c --------------------------------------------------------- */

/* Reads the keyboard into the terminal shown. Returns TRUE if the menu should
   open. */
int bmmainframe_read_input(void);
/* Types TEXT on it. */
void bmmainframe_type_text(const char *text);
/* Forgets the key held and what was typed ahead (before a menu opens). */
void bmmainframe_release_keys(void);

/* ---- menu.c ---------------------------------------------------------------- */

void bmmainframe_menu(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_PORT_H_ */
