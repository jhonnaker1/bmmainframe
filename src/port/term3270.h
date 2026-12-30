/*
 * term3270.h - an IBM 3270 display terminal (term3270.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_TERM3270_H_
#define BMMAINFRAME_TERM3270_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A model 2: 24 lines of 80. */
#define T3270_ROWS 24
#define T3270_COLS 80
#define T3270_SIZE (T3270_ROWS * T3270_COLS)

/* The keys that send something to the mainframe (their AIDs). */
enum {
	T3270_NO_AID = 0x60,
	T3270_ENTER = 0x7d,
	T3270_CLEAR = 0x6d,
	T3270_PA1 = 0x6c, T3270_PA2 = 0x6e, T3270_PA3 = 0x6b
	/* PF1-24: t3270_pf() */
};

/* The keys that work on the screen alone. */
enum t3270_key {
	T3270_UP, T3270_DOWN, T3270_LEFT, T3270_RIGHT, T3270_HOME,
	T3270_TAB, T3270_BACKTAB, T3270_NEWLINE, T3270_BACKSPACE,
	T3270_DELETE, T3270_INSERT, T3270_ERASE_EOF, T3270_ERASE_INPUT, T3270_RESET
};

/* Why the keyboard is locked. */
enum t3270_lock {
	T3270_UNLOCKED,
	T3270_LOCK_OFF,        /* the mainframe hasn't written yet */
	T3270_LOCK_WAIT,       /* it has the last input: X clock */
	T3270_LOCK_PROTECTED,  /* typed in the wrong place: X with a person */
	T3270_LOCK_FULL,       /* no room to insert: X person > */
	T3270_LOCK_NUMERIC     /* a letter where a number goes */
};

struct term3270 {
	/* EBCDIC, and where IS_FIELD is set the field's attribute. */
	uint8_t text[T3270_SIZE];
	uint8_t is_field[T3270_SIZE];
	int cursor;
	int insert;
	enum t3270_lock lock;
	uint8_t aid;
	unsigned alarms;       /* times it was rung */
	unsigned changes;      /* counts up whenever the screen does */
	/* For a copy of the screen (netconsole.c): the number of the last write
	   from the mainframe, and which one last wrote each place (the same
	   character again, too), the cursor's and the whole screen. */
	unsigned writes;
	unsigned written[T3270_SIZE], cursor_written, erased;

	/* Where to send to: FALSE if there is no room. */
	int (*send)(void *arg, const uint8_t *data, unsigned n);
	void *arg;

	/* The telnet connection, and the record being received. */
	int telnet;
	uint8_t command;
	uint8_t will[4], doing[4];
	uint8_t option[16];
	unsigned option_n;
	uint8_t record[8192];
	unsigned record_n;
	int address;           /* the buffer address */
};

/* Switches it on: a blank screen, not connected. */
void t3270_init(struct term3270 *t, int (*send)(void *arg, const uint8_t *data, unsigned n),
                void *arg);
/* A byte from the mainframe. */
void t3270_receive(struct term3270 *t, uint8_t byte);

/* Typing: a character (EBCDIC), a local key, or one that sends. */
void t3270_type(struct term3270 *t, uint8_t c);
void t3270_press(struct term3270 *t, enum t3270_key key);
void t3270_send_aid(struct term3270 *t, uint8_t aid);
uint8_t t3270_pf(int n);

/* What was typed at a copy of the screen: C at POS (FALSE, and nothing is
   changed, if POS is protected), and that the field with POS was typed in. */
int t3270_put_typed(struct term3270 *t, int pos, uint8_t c);
void t3270_touch(struct term3270 *t, int pos);

/* How the character at POS is shown. */
#define T3270_BRIGHT    0x01
#define T3270_HIDDEN    0x02   /* a password */
#define T3270_PROTECTED 0x04
unsigned t3270_look(const struct term3270 *t, int pos);

/* EBCDIC (code page 037) from ASCII and back; ? and blank for others. */
uint8_t t3270_from_ascii(int c);
int t3270_to_ascii(uint8_t c);
/* Line ROW (0-23) as ASCII, without the blanks at its end. */
void t3270_line(const struct term3270 *t, int row, char out[T3270_COLS + 1]);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_TERM3270_H_ */
