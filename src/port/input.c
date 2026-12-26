/*
 * input.c - the keyboard as a 3270 terminal's, for BMMainframe.
 *
 * Once a frame, the keys pressed since go to the terminal shown:
 *
 *   F1 to F12             PF1 to PF12; with Shift PF13 to PF24
 *   Alt+1 to Alt+3        PA1 to PA3 (Page Up is PA1 as well, Page Down PA2)
 *   Enter                 Enter; with Shift the 3270's New Line key
 *   Alt+C, Scroll Lock    Clear
 *   Esc                   Reset
 *   End                   Erase EOF; with Ctrl or Shift Erase Input
 *   Tab, Home, arrows, Insert, Delete, Backspace
 *
 * and these are BMMainframe's own:
 *
 *   Pause, Ctrl+F12       the menu (F12 alone is PF12, unlike in the other BM
 *                         emulators)
 *   Ctrl+Shift+F12, Print Screen   a screen capture (screen_capture.c)
 *   Ctrl+F1 to Ctrl+F6    which terminal is shown
 *
 * The keyboard is a US one. ^ types the mainframe's "not" sign, Alt+4 its
 * cent sign.
 *
 * What is typed while the mainframe has the terminal (X and a clock on the
 * status line) waits, and goes in when it is ready. After typing in the wrong
 * place (X and a person) a real 3270 waits for Reset; here moving the cursor
 * resets it too.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <string.h>

#include "../host.h"
#include "bmmainframe.h"
#include "osd.h"
#include "screen_capture.h"
#include "terminals.h"

#define REPEAT_DELAY 0.40
#define REPEAT_RATE  0.05

/* What a key does to the terminal. */
enum { DO_NOTHING, DO_TYPE, DO_PRESS, DO_SEND };
struct action {
	uint8_t kind, value;
};

/* ---- What a key is -------------------------------------------------------------- */

#define MOD_CTRL  0x11
#define MOD_SHIFT 0x22
#define MOD_ALT   0x44

/* The character a key types (US layout), or 0. */
static int key_char(int usage, int shift)
{
	static const char normal[] = "1234567890\n\033\b\t -=[]\\#;'`,./";
	static const char shifted[] = "!@#$%^&*()\n\033\b\t _+{}|~:\"~<>?";
	static const char keypad[] = "/*-+\n1234567890.";
	int c = 0;
	if (usage >= USAGE_A && usage <= USAGE_Z) {
		c = (shift ? 'A' : 'a') + usage - USAGE_A;
	} else if (usage >= USAGE_1 && usage <= USAGE_SLASH) {
		c = (shift ? shifted : normal)[usage - USAGE_1];
	} else if (usage >= USAGE_KP_DIVIDE && usage <= USAGE_KP_PERIOD) {
		c = keypad[usage - USAGE_KP_DIVIDE];
	}
	return c >= ' ' ? c : 0;
}

static struct action key_action(int usage, unsigned mods)
{
	int shift = (mods & MOD_SHIFT) != 0, c;
	struct action a = {DO_NOTHING, 0};
#define ACTION(k, v) ((struct action) {k, (uint8_t) (v)})
	if (usage >= USAGE_F1 && usage <= USAGE_F12)
		return ACTION(DO_SEND, t3270_pf(usage - USAGE_F1 + 1 + (shift ? 12 : 0)));
	switch (usage) {
	case USAGE_RETURN:
		return shift ? ACTION(DO_PRESS, T3270_NEWLINE) : ACTION(DO_SEND, T3270_ENTER);
	case USAGE_KP_ENTER: return ACTION(DO_SEND, T3270_ENTER);
	case USAGE_SCROLL_LOCK: return ACTION(DO_SEND, T3270_CLEAR);
	case USAGE_PAGEUP: return ACTION(DO_SEND, T3270_PA1);
	case USAGE_PAGEDOWN: return ACTION(DO_SEND, T3270_PA2);
	case USAGE_ESCAPE: return ACTION(DO_PRESS, T3270_RESET);
	case USAGE_TAB: return ACTION(DO_PRESS, shift ? T3270_BACKTAB : T3270_TAB);
	case USAGE_BACKSPACE: return ACTION(DO_PRESS, T3270_BACKSPACE);
	case USAGE_DELETE: return ACTION(DO_PRESS, T3270_DELETE);
	case USAGE_INSERT: return ACTION(DO_PRESS, T3270_INSERT);
	case USAGE_HOME: return ACTION(DO_PRESS, T3270_HOME);
	case USAGE_END:
		return ACTION(DO_PRESS, shift || (mods & MOD_CTRL) ? T3270_ERASE_INPUT : T3270_ERASE_EOF);
	case USAGE_UP: return ACTION(DO_PRESS, T3270_UP);
	case USAGE_DOWN: return ACTION(DO_PRESS, T3270_DOWN);
	case USAGE_LEFT: return ACTION(DO_PRESS, T3270_LEFT);
	case USAGE_RIGHT: return ACTION(DO_PRESS, T3270_RIGHT);
	}
	if (mods & MOD_ALT) {
		switch (usage) {
		case USAGE_1: return ACTION(DO_SEND, T3270_PA1);
		case USAGE_1 + 1: return ACTION(DO_SEND, T3270_PA2);
		case USAGE_1 + 2: return ACTION(DO_SEND, T3270_PA3);
		case USAGE_1 + 3: return ACTION(DO_TYPE, 0x4a);   /* cent */
		case USAGE_A + 2: return ACTION(DO_SEND, T3270_CLEAR);
		}
		return a;
	}
	if (mods & MOD_CTRL)
		return a;
	c = key_char(usage, shift);
	if (c == '^')
		return ACTION(DO_TYPE, 0x5f);              /* not */
	return c != 0 ? ACTION(DO_TYPE, t3270_from_ascii(c)) : a;
#undef ACTION
}

/* ---- To the terminal ------------------------------------------------------------ */

/* What waits until the terminal is ready. */
#define WAITING 128
static struct action waiting[SHOWN_TERMINALS][WAITING];
static int waiting_n[SHOWN_TERMINALS];

static void do_action(struct term3270 *t, struct action a)
{
	int wrong = t->lock == T3270_LOCK_PROTECTED || t->lock == T3270_LOCK_FULL
	            || t->lock == T3270_LOCK_NUMERIC;
	switch (a.kind) {
	case DO_TYPE: t3270_type(t, a.value); break;
	case DO_PRESS:
		if (wrong && a.value <= T3270_NEWLINE)
			t3270_press(t, T3270_RESET);
		t3270_press(t, (enum t3270_key) a.value);
		break;
	case DO_SEND: t3270_send_aid(t, a.value); break;
	}
}

static int busy(const struct term3270 *t)
{
	return t->lock == T3270_LOCK_WAIT || t->lock == T3270_LOCK_OFF;
}

/* What waited, as far as the terminal takes it. */
static void send_waiting(void)
{
	int n;
	for (n = 0; n < terminals_shown(); n++) {
		struct term3270 *t = terminal(n);
		int done = 0;
		while (done < waiting_n[n] && !busy(t))
			do_action(t, waiting[n][done++]);
		waiting_n[n] -= done;
		memmove(waiting[n], waiting[n] + done, (size_t) waiting_n[n] * sizeof waiting[n][0]);
	}
}

static void act(struct action a)
{
	int n = bmmainframe_shown_terminal();
	struct term3270 *t = terminal(n);
	if (t == NULL || a.kind == DO_NOTHING)
		return;
	/* Reset gives up what was typed ahead, and unlocks the keyboard. */
	if (a.kind == DO_PRESS && a.value == T3270_RESET)
		waiting_n[n] = 0;
	else if (waiting_n[n] > 0 || busy(t)) {
		if (waiting_n[n] < WAITING)
			waiting[n][waiting_n[n]++] = a;
		return;
	}
	do_action(t, a);
}

void bmmainframe_type_text(const char *text)
{
	for (; *text != '\0'; text++)
		act((struct action) {DO_TYPE, t3270_from_ascii((unsigned char) *text)});
}

/* ---- The keyboard ---------------------------------------------------------------- */

static int menu_requested;
static int repeat_usage = -1;
static struct action repeat_action;
static double repeat_next;

void bmmainframe_release_keys(void)
{
	int n;
	repeat_usage = -1;
	for (n = 0; n < SHOWN_TERMINALS; n++)
		waiting_n[n] = 0;
}

/* BMMainframe's own keys. Returns TRUE if it was one. */
static int own_key(int usage, unsigned mods)
{
	if (usage == USAGE_POWER) {        /* Shut Down (the Pi 400 sends it for Fn+F10) */
		bmmainframe_request_power(1);
		return TRUE;
	}
	if (usage == USAGE_PRINT_SCREEN) {
		bmmainframe_capture_key();
		return TRUE;
	}
	if (usage == KEY_MENU || (usage == USAGE_F12 && (mods & MOD_CTRL))) {
		if (usage == USAGE_F12 && (mods & MOD_SHIFT))
			bmmainframe_capture_key();
		else
			menu_requested = TRUE;
		return TRUE;
	}
	if (usage >= USAGE_F1 && usage < USAGE_F1 + SHOWN_TERMINALS && (mods & MOD_CTRL)) {
		char text[40];
		int n = usage - USAGE_F1;
		if (n < terminals_shown())
			bmmainframe_show_terminal(n);
		else {
			snprintf(text, sizeof text, "There is no terminal %d", n + 1);
			osd_notify(text);
		}
		return TRUE;
	}
	return FALSE;
}

static void keyboard(void)
{
	int usage, pressed;
	double now = host_time();
	while (host_key_event(&usage, &pressed)) {
		unsigned mods = host_key_modifiers();
		struct action a;
		if (!pressed) {
			if (usage == repeat_usage)
				repeat_usage = -1;
			continue;
		}
		if (own_key(usage, mods))
			continue;
		a = key_action(usage, mods);
		if (a.kind == DO_NOTHING)
			continue;
		act(a);
		/* Characters and the cursor repeat; what the mainframe is sent
		   doesn't, nor Insert, which would go on and off. */
		repeat_usage = a.kind == DO_SEND || usage == USAGE_INSERT ? -1 : usage;
		repeat_action = a;
		repeat_next = now + REPEAT_DELAY;
	}
	if (repeat_usage >= 0 && now >= repeat_next) {
		act(repeat_action);
		repeat_next = now + REPEAT_RATE;
	}
}

/* A gamepad only opens the menu. */
static void pads(void)
{
	static int last[HOST_PADS];
	int pad;
	for (pad = 0; pad < HOST_PADS; pad++) {
		int state = host_pad_state(pad), menu;
		if (state < 0)
			state = 0;
		menu = (state & HOST_PAD_HOME)
		       || ((state & HOST_PAD_SELECT) && (state & HOST_PAD_START));
		if (menu && !last[pad])
			menu_requested = TRUE;
		last[pad] = menu;
	}
}

int bmmainframe_read_input(void)
{
	int r;
	send_waiting();
	keyboard();
	pads();
	r = menu_requested;
	menu_requested = FALSE;
	return r;
}
