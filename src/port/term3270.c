/*
 * term3270.c - an IBM 3270 display terminal, as a TN3270 terminal of the
 * simulator's 3270 controller (simh.c's lines).
 *
 * The data stream is as in IBM's 3270 Information Display System: Data Stream
 * Programmer's Reference (GA23-0059); the connection is telnet with the
 * terminal type, binary and end of record options (RFC 1576). It is a
 * 3278 model 2: base attributes only, no colours or highlighting of its own.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <string.h>

#include "term3270.h"

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

/* ---- Characters --------------------------------------------------------------- */

/* Code page 037 for the printable ASCII characters, from the blank on. */
static const uint8_t ascii_037[95] = {
	0x40, 0x5a, 0x7f, 0x7b, 0x5b, 0x6c, 0x50, 0x7d, 0x4d, 0x5d, 0x5c, 0x4e, 0x6b, 0x60, 0x4b, 0x61,
	0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0x7a, 0x5e, 0x4c, 0x7e, 0x6e, 0x6f,
	0x7c, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6,
	0xd7, 0xd8, 0xd9, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xba, 0xe0, 0xbb, 0xb0, 0x6d,
	0x79, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96,
	0x97, 0x98, 0x99, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xc0, 0x4f, 0xd0, 0xa1
};

uint8_t t3270_from_ascii(int c)
{
	return c >= ' ' && c < 127 ? ascii_037[c - ' '] : 0x6f;
}

int t3270_to_ascii(uint8_t c)
{
	int i;
	for (i = 0; i < 95; i++)
		if (ascii_037[i] == c)
			return ' ' + i;
	return ' ';
}

void t3270_line(const struct term3270 *t, int row, char out[T3270_COLS + 1])
{
	int col, n = 0;
	for (col = 0; col < T3270_COLS; col++) {
		int pos = row * T3270_COLS + col;
		int c = t->is_field[pos] || (t3270_look(t, pos) & T3270_HIDDEN) ? ' '
		        : t3270_to_ascii(t->text[pos]);
		out[col] = (char) c;
		if (c != ' ')
			n = col + 1;
	}
	out[n] = '\0';
}

/* The 6-bit codes of buffer addresses and attributes as graphic characters. */
static const uint8_t code6[64] = {
	0x40, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
	0x50, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
	0x60, 0x61, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
	0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f
};

/* ---- Fields --------------------------------------------------------------------- */

#define ATTR_PROTECTED 0x20
#define ATTR_NUMERIC   0x10
#define ATTR_DISPLAY   0x0c    /* 0 or 4 normal, 8 bright, C not shown */
#define ATTR_MODIFIED  0x01

static int next(int pos)
{
	return pos + 1 < T3270_SIZE ? pos + 1 : 0;
}

static int back(int pos)
{
	return pos > 0 ? pos - 1 : T3270_SIZE - 1;
}

/* The attribute's position for POS (its own if it is one), or -1 if the
   screen has no fields. */
static int field_of(const struct term3270 *t, int pos)
{
	int i, p = pos;
	for (i = 0; i < T3270_SIZE; i++) {
		if (t->is_field[p])
			return p;
		p = back(p);
	}
	return -1;
}

static int protected_at(const struct term3270 *t, int pos)
{
	int f;
	if (t->is_field[pos])
		return TRUE;
	f = field_of(t, pos);
	return f >= 0 && (t->text[f] & ATTR_PROTECTED) != 0;
}

unsigned t3270_look(const struct term3270 *t, int pos)
{
	int f = field_of(t, pos);
	unsigned look = 0;
	if (f < 0)
		return 0;
	if ((t->text[f] & ATTR_DISPLAY) == 0x08)
		look |= T3270_BRIGHT;
	if ((t->text[f] & ATTR_DISPLAY) == 0x0c)
		look |= T3270_HIDDEN;
	if (t->text[f] & ATTR_PROTECTED)
		look |= T3270_PROTECTED;
	return look;
}

static void set_modified(struct term3270 *t, int pos)
{
	int f = field_of(t, pos);
	if (f >= 0)
		t->text[f] |= ATTR_MODIFIED;
}

/* The first place to type after the attribute at or after POS, looking all
   the way round; -1 if there is none. */
static int next_unprotected(const struct term3270 *t, int pos)
{
	int i;
	for (i = 0; i < T3270_SIZE; i++) {
		if (t->is_field[pos] && !(t->text[pos] & ATTR_PROTECTED) && !t->is_field[next(pos)])
			return next(pos);
		pos = next(pos);
	}
	return -1;
}

/* ---- Sending ---------------------------------------------------------------------- */

enum { IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251, SB = 250, SE = 240, EOR = 239 };
enum { OPT_BINARY = 0, OPT_TERMINAL_TYPE = 24, OPT_EOR = 25 };

struct reply {
	uint8_t data[T3270_SIZE * 4 + 16];
	unsigned n;
};

static void add(struct reply *r, uint8_t b)
{
	if (r->n + 2 > sizeof r->data)
		return;
	r->data[r->n++] = b;
	if (b == IAC)
		r->data[r->n++] = IAC;
}

static void add_address(struct reply *r, int pos)
{
	add(r, code6[(pos >> 6) & 63]);
	add(r, code6[pos & 63]);
}

static void finish(struct term3270 *t, struct reply *r)
{
	static const uint8_t end[2] = {IAC, EOR};
	if (r->n + 2 > sizeof r->data)
		return;
	memcpy(r->data + r->n, end, 2);
	t->send(t->arg, r->data, r->n + 2);
}

/* The fields that were typed in; for Clear and PA keys only which it was. */
static void read_modified(struct term3270 *t, int all)
{
	static struct reply r;
	int start, pos, i;
	r.n = 0;
	add(&r, t->aid);
	if (!all && (t->aid == T3270_CLEAR || t->aid == T3270_PA1 || t->aid == T3270_PA2
	             || t->aid == T3270_PA3)) {
		finish(t, &r);
		return;
	}
	add_address(&r, t->cursor);
	start = field_of(t, T3270_SIZE - 1);
	if (start < 0) {
		for (pos = 0; pos < T3270_SIZE; pos++)
			if (t->text[pos] != 0)
				add(&r, t->text[pos]);
		finish(t, &r);
		return;
	}
	/* From the first attribute on the screen; the last field may run on
	   at the top. */
	for (i = 0; i < T3270_SIZE; i++) {
		if (!t->is_field[i] || !(t->text[i] & ATTR_MODIFIED))
			continue;
		add(&r, 0x11);
		add_address(&r, next(i));
		for (pos = next(i); !t->is_field[pos]; pos = next(pos))
			if (t->text[pos] != 0)
				add(&r, t->text[pos]);
	}
	finish(t, &r);
}

static void read_buffer(struct term3270 *t)
{
	static struct reply r;
	int pos;
	r.n = 0;
	add(&r, t->aid);
	add_address(&r, t->cursor);
	for (pos = 0; pos < T3270_SIZE; pos++) {
		if (t->is_field[pos]) {
			add(&r, 0x1d);
			add(&r, code6[t->text[pos] & 63]);
		} else {
			add(&r, t->text[pos]);
		}
	}
	finish(t, &r);
}

/* ---- What the mainframe writes ------------------------------------------------------ */

static void clear_screen(struct term3270 *t)
{
	int pos;
	t->erased = t->cursor_written = ++t->writes;
	for (pos = 0; pos < T3270_SIZE; pos++)
		t->written[pos] = t->writes;
	memset(t->text, 0, sizeof t->text);
	memset(t->is_field, 0, sizeof t->is_field);
	t->cursor = 0;
	t->address = 0;
}

static int decode_address(const uint8_t *p)
{
	int a = (p[0] & 0xc0) == 0 ? (p[0] << 8) | p[1] : ((p[0] & 0x3f) << 6) | (p[1] & 0x3f);
	return a < T3270_SIZE ? a : -1;
}

static void put(struct term3270 *t, uint8_t c)
{
	t->is_field[t->address] = FALSE;
	t->text[t->address] = c;
	t->written[t->address] = t->writes;
	t->address = next(t->address);
}

static void start_field(struct term3270 *t, uint8_t attribute)
{
	t->is_field[t->address] = TRUE;
	t->text[t->address] = attribute & 0x3f;
	t->written[t->address] = t->writes;
	t->address = next(t->address);
}

static void erase_unprotected(struct term3270 *t, int from, int to)
{
	int pos = from;
	do {
		if (!protected_at(t, pos)) {
			t->text[pos] = 0;
			t->written[pos] = t->writes;
		}
		pos = next(pos);
	} while (pos != to);
}

static void unlock(struct term3270 *t)
{
	t->lock = T3270_UNLOCKED;
	t->aid = T3270_NO_AID;
}

static void write_data(struct term3270 *t, const uint8_t *p, unsigned n)
{
	const uint8_t *end = p + n;
	uint8_t wcc;
	int pos, after_program_tab = FALSE;
	if (n == 0)
		return;
	wcc = *p++;
	if (wcc & 0x01)
		for (pos = 0; pos < T3270_SIZE; pos++)
			if (t->is_field[pos])
				t->text[pos] &= (uint8_t) ~ATTR_MODIFIED;
	while (p < end) {
		uint8_t c = *p++;
		int tabbed = after_program_tab;
		after_program_tab = FALSE;
		switch (c) {
		case 0x11:                      /* SBA: set buffer address */
			if (end - p < 2)
				goto done;
			pos = decode_address(p);
			p += 2;
			if (pos < 0)
				goto done;
			t->address = pos;
			break;
		case 0x1d:                      /* SF: start field */
			if (end - p < 1)
				goto done;
			start_field(t, *p++);
			break;
		case 0x29:                      /* SFE: only its base attribute */
		case 0x2c: {                    /* MF: modify field */
			unsigned pairs, i;
			int attribute = c == 0x29 ? 0 : -1;
			if (end - p < 1)
				goto done;
			pairs = *p++;
			if ((unsigned) (end - p) < pairs * 2)
				goto done;
			for (i = 0; i < pairs; i++, p += 2)
				if (p[0] == 0xc0)
					attribute = p[1] & 0x3f;
			if (c == 0x29) {
				start_field(t, (uint8_t) attribute);
			} else {
				if (attribute >= 0 && t->is_field[t->address])
					t->text[t->address] = (uint8_t) attribute;
				t->address = next(t->address);
			}
			break;
		}
		case 0x28:                      /* SA: colours and so on */
			if (end - p < 2)
				goto done;
			p += 2;
			break;
		case 0x13:                      /* IC: insert cursor */
			t->cursor = t->address;
			t->cursor_written = t->writes;
			break;
		case 0x05: {                    /* PT: program tab */
			int to = t->is_field[t->address] && !(t->text[t->address] & ATTR_PROTECTED)
			         ? next(t->address) : -1;
			if (to < 0) {
				/* Not past the end of the screen: from there to the top. */
				for (pos = t->address; pos < T3270_SIZE; pos++)
					if (t->is_field[pos] && !(t->text[pos] & ATTR_PROTECTED))
						break;
				to = pos < T3270_SIZE ? next(pos) : 0;
				/* After text it also blanks the rest of the field. */
				if (tabbed)
					for (pos = t->address; pos < T3270_SIZE && !t->is_field[pos]; pos++) {
						t->text[pos] = 0;
						t->written[pos] = t->writes;
					}
			}
			t->address = to;
			break;
		}
		case 0x3c: {                    /* RA: repeat to address */
			uint8_t with;
			if (end - p < 3)
				goto done;
			pos = decode_address(p);
			p += 2;
			with = *p++;
			if (with == 0x08) {         /* a graphic escape first */
				if (end - p < 1)
					goto done;
				with = *p++;
			}
			if (pos < 0)
				goto done;
			do
				put(t, with);
			while (t->address != pos);
			break;
		}
		case 0x12:                      /* EUA: erase unprotected to address */
			if (end - p < 2)
				goto done;
			pos = decode_address(p);
			p += 2;
			if (pos < 0)
				goto done;
			erase_unprotected(t, t->address, pos);
			t->address = pos;
			break;
		case 0x08:                      /* GE: a character of the APL set */
			if (end - p < 1)
				goto done;
			put(t, *p++);
			break;
		default:
			put(t, c);
			after_program_tab = TRUE;
			break;
		}
	}
done:
	if (wcc & 0x04)
		t->alarms++;
	if (wcc & 0x02)
		unlock(t);
}

static void erase_all_unprotected(struct term3270 *t)
{
	int pos;
	for (pos = 0; pos < T3270_SIZE; pos++) {
		if (t->is_field[pos]) {
			if (!(t->text[pos] & ATTR_PROTECTED))
				t->text[pos] &= (uint8_t) ~ATTR_MODIFIED;
		} else if (!protected_at(t, pos)) {
			t->text[pos] = 0;
			t->written[pos] = t->writes;
		}
	}
	pos = next_unprotected(t, 0);
	t->cursor = pos < 0 ? 0 : pos;
	t->cursor_written = t->writes;
	unlock(t);
}

/* What the terminal can do, for a program that asks (a query reply): a
   screen of 24 lines of 80, and nothing more. */
static void query_reply(struct term3270 *t)
{
	static const uint8_t fields[] = {
		0x00, 0x07, 0x81, 0x80, 0x80, 0x81, 0xa6,       /* summary */
		0x00, 0x17, 0x81, 0x81, 0x01, 0x00, 0, 80, 0, 24, 0x01,
		0x00, 0x0a, 0x02, 0xe5, 0x00, 0x02, 0x00, 0x6f, /* usable area */
		9, 16, T3270_SIZE >> 8, T3270_SIZE & 0xff,
		0x00, 0x11, 0x81, 0xa6, 0x00, 0x00, 0x0b, 0x01, /* implicit partition */
		0x00, 0, 80, 0, 24, 0, 80, 0, 24
	};
	static struct reply r;
	unsigned i;
	r.n = 0;
	add(&r, 0x88);
	for (i = 0; i < sizeof fields; i++)
		add(&r, fields[i]);
	finish(t, &r);
}

static void do_command(struct term3270 *t, const uint8_t *p, unsigned n, int depth);

static void structured_fields(struct term3270 *t, const uint8_t *p, unsigned n, int depth)
{
	while (n >= 3) {
		unsigned len = (unsigned) p[0] << 8 | p[1];
		if (len == 0 || len > n)
			len = n;
		if (len < 3)
			return;
		if (p[2] == 0x01 && len >= 5 && (p[4] == 0x02 || p[4] == 0x03))
			query_reply(t);                 /* read partition: query */
		else if (p[2] == 0x40 && len >= 5 && depth == 0)
			do_command(t, p + 4, len - 4, 1); /* outbound 3270 data stream */
		p += len;
		n -= len;
	}
}

static void do_command(struct term3270 *t, const uint8_t *p, unsigned n, int depth)
{
	if (n == 0)
		return;
	t->changes++;
	t->writes++;
	switch (*p) {
	case 0xf5: case 0x05:           /* erase/write */
	case 0x7e: case 0x0d:           /* and the other size: this has one */
		clear_screen(t);
		t->insert = FALSE;
		if (t->lock == T3270_LOCK_OFF)
			t->lock = T3270_LOCK_WAIT;
		write_data(t, p + 1, n - 1);
		break;
	case 0xf1: case 0x01:           /* write */
		write_data(t, p + 1, n - 1);
		break;
	case 0x6f: case 0x0f:
		erase_all_unprotected(t);
		break;
	case 0xf2: case 0x02:
		read_buffer(t);
		break;
	case 0x6e: case 0x3e:
		read_modified(t, *p == 0x3e);
		break;
	case 0xf3: case 0x11:           /* write structured field */
		structured_fields(t, p + 1, n - 1, depth);
		break;
	default:
		break;
	}
}

/* ---- Telnet --------------------------------------------------------------------------- */

enum { T_DATA, T_IAC, T_OPTION, T_SB, T_SB_IAC };

static int option_index(uint8_t option)
{
	return option == OPT_BINARY ? 0 : option == OPT_TERMINAL_TYPE ? 1
	       : option == OPT_EOR ? 2 : -1;
}

static void answer(struct term3270 *t, uint8_t command, uint8_t option)
{
	uint8_t reply[3] = {IAC, 0, option};
	int i = option_index(option);
	switch (command) {
	case DO:
		if (i >= 0 && t->will[i])
			return;                 /* agreed already */
		if (i >= 0)
			t->will[i] = TRUE;
		reply[1] = i >= 0 ? WILL : WONT;
		break;
	case WILL:
		if (i >= 0 && t->doing[i])
			return;
		if (i >= 0)
			t->doing[i] = TRUE;
		reply[1] = i >= 0 ? DO : DONT;
		break;
	default:
		return;
	}
	t->send(t->arg, reply, 3);
}

static void suboption(struct term3270 *t)
{
	static const uint8_t type[] = "\xff\xfa\x18\x00" "IBM-3278-2-E" "\xff\xf0";
	if (t->option_n >= 2 && t->option[0] == OPT_TERMINAL_TYPE && t->option[1] == 1)
		t->send(t->arg, type, sizeof type - 1);
}

void t3270_receive(struct term3270 *t, uint8_t b)
{
	switch (t->telnet) {
	case T_DATA:
		if (b == IAC)
			t->telnet = T_IAC;
		else if (t->record_n < sizeof t->record)
			t->record[t->record_n++] = b;
		break;
	case T_IAC:
		t->telnet = T_DATA;
		switch (b) {
		case IAC:
			if (t->record_n < sizeof t->record)
				t->record[t->record_n++] = b;
			break;
		case EOR:
			do_command(t, t->record, t->record_n, 0);
			t->record_n = 0;
			break;
		case SB:
			t->option_n = 0;
			t->telnet = T_SB;
			break;
		case DO: case DONT: case WILL: case WONT:
			t->command = b;
			t->telnet = T_OPTION;
			break;
		}
		break;
	case T_OPTION:
		t->telnet = T_DATA;
		answer(t, t->command, b);
		break;
	case T_SB:
		if (b == IAC)
			t->telnet = T_SB_IAC;
		else if (t->option_n < sizeof t->option)
			t->option[t->option_n++] = b;
		break;
	case T_SB_IAC:
		if (b == SE) {
			suboption(t);
			t->telnet = T_DATA;
		} else {
			t->telnet = T_SB;
		}
		break;
	}
}

void t3270_init(struct term3270 *t, int (*send)(void *arg, const uint8_t *data, unsigned n),
                void *arg)
{
	unsigned changes = t->changes, writes = t->writes;
	memset(t, 0, sizeof *t);
	t->writes = writes;
	clear_screen(t);
	t->send = send;
	t->arg = arg;
	t->aid = T3270_NO_AID;
	t->lock = T3270_LOCK_OFF;
	t->changes = changes + 1;
}

/* ---- The keyboard ------------------------------------------------------------------------ */

uint8_t t3270_pf(int n)
{
	static const uint8_t aid[24] = {
		0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0x7a, 0x7b, 0x7c,
		0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0x4a, 0x4b, 0x4c
	};
	return n >= 1 && n <= 24 ? aid[n - 1] : T3270_NO_AID;
}

void t3270_send_aid(struct term3270 *t, uint8_t aid)
{
	if (t->lock != T3270_UNLOCKED || aid == T3270_NO_AID)
		return;
	t->aid = aid;
	t->lock = T3270_LOCK_WAIT;
	t->insert = FALSE;
	t->changes++;
	if (aid == T3270_CLEAR)
		clear_screen(t);
	read_modified(t, FALSE);
}

/* Makes room at the cursor for a character: a null further on goes.
   FALSE if the field is full. */
static int open_gap(struct term3270 *t)
{
	int end = t->cursor, pos, i;
	for (i = 0; i < T3270_SIZE; i++) {
		if (t->is_field[end])
			return FALSE;
		if (t->text[end] == 0)
			break;
		end = next(end);
	}
	if (i == T3270_SIZE)
		return FALSE;
	for (pos = end; pos != t->cursor; pos = back(pos))
		t->text[pos] = t->text[back(pos)];
	return TRUE;
}

void t3270_type(struct term3270 *t, uint8_t c)
{
	int f;
	if (t->lock != T3270_UNLOCKED)
		return;
	t->changes++;
	if (protected_at(t, t->cursor)) {
		t->lock = T3270_LOCK_PROTECTED;
		return;
	}
	f = field_of(t, t->cursor);
	if (f >= 0 && (t->text[f] & ATTR_NUMERIC) && !((c >= 0xf0 && c <= 0xf9)
	                                               || c == 0x4b || c == 0x60 || c == 0x1c)) {
		t->lock = T3270_LOCK_NUMERIC;
		return;
	}
	if (t->insert && t->text[t->cursor] != 0 && !open_gap(t)) {
		t->lock = T3270_LOCK_FULL;
		return;
	}
	t->text[t->cursor] = c;
	set_modified(t, t->cursor);
	t->cursor = next(t->cursor);
	/* At the end of the field the cursor goes to the next: past the
	   attribute, or over a protected field that skips. */
	if (t->is_field[t->cursor]) {
		uint8_t a = t->text[t->cursor];
		if ((a & (ATTR_PROTECTED | ATTR_NUMERIC)) == (ATTR_PROTECTED | ATTR_NUMERIC)) {
			int pos = next_unprotected(t, t->cursor);
			t->cursor = pos < 0 ? 0 : pos;
		} else {
			t->cursor = next(t->cursor);
		}
	}
}

int t3270_put_typed(struct term3270 *t, int pos, uint8_t c)
{
	if (protected_at(t, pos))
		return FALSE;
	t->text[pos] = c;
	set_modified(t, pos);
	t->changes++;
	return TRUE;
}

void t3270_touch(struct term3270 *t, int pos)
{
	if (!protected_at(t, pos)) {
		set_modified(t, pos);
		t->changes++;
	}
}

static void delete_character(struct term3270 *t)
{
	int pos = t->cursor, i;
	if (protected_at(t, pos)) {
		t->lock = T3270_LOCK_PROTECTED;
		return;
	}
	for (i = 0; i < T3270_SIZE - 1; i++) {
		int from = next(pos);
		if (t->is_field[from] || (field_of(t, from) < 0 && from % T3270_COLS == 0))
			break;
		t->text[pos] = t->text[from];
		pos = from;
	}
	t->text[pos] = 0;
	set_modified(t, t->cursor);
}

static void erase_to_end(struct term3270 *t)
{
	int pos = t->cursor;
	if (protected_at(t, pos)) {
		t->lock = T3270_LOCK_PROTECTED;
		return;
	}
	set_modified(t, pos);
	do {
		t->text[pos] = 0;
		pos = next(pos);
	} while (!t->is_field[pos] && pos != 0);
}

static void erase_input(struct term3270 *t)
{
	int pos;
	for (pos = 0; pos < T3270_SIZE; pos++) {
		if (t->is_field[pos]) {
			if (!(t->text[pos] & ATTR_PROTECTED))
				t->text[pos] &= (uint8_t) ~ATTR_MODIFIED;
		} else if (!protected_at(t, pos)) {
			t->text[pos] = 0;
		}
	}
	pos = next_unprotected(t, 0);
	t->cursor = pos < 0 ? 0 : pos;
}

void t3270_press(struct term3270 *t, enum t3270_key key)
{
	int pos;
	t->changes++;
	if (key == T3270_RESET) {
		/* An operator's mistake is over; waiting for the mainframe isn't. */
		if (t->lock != T3270_LOCK_OFF && t->lock != T3270_LOCK_WAIT)
			t->lock = T3270_UNLOCKED;
		t->insert = FALSE;
		return;
	}
	if (t->lock != T3270_UNLOCKED)
		return;
	switch (key) {
	case T3270_UP: t->cursor = (t->cursor + T3270_SIZE - T3270_COLS) % T3270_SIZE; break;
	case T3270_DOWN: t->cursor = (t->cursor + T3270_COLS) % T3270_SIZE; break;
	case T3270_BACKSPACE:
	case T3270_LEFT: t->cursor = back(t->cursor); break;
	case T3270_RIGHT: t->cursor = next(t->cursor); break;
	case T3270_HOME:
		pos = next_unprotected(t, T3270_SIZE - 1);
		/* From the top: a field that starts at the very end begins there. */
		t->cursor = pos < 0 ? 0 : pos;
		break;
	case T3270_TAB:
		pos = next_unprotected(t, t->cursor);
		t->cursor = pos < 0 ? 0 : pos;
		break;
	case T3270_NEWLINE: {
		int i;
		pos = (t->cursor / T3270_COLS + 1) % T3270_ROWS * T3270_COLS;
		for (i = 0; i < T3270_SIZE && protected_at(t, pos); i++)
			pos = next(pos);
		t->cursor = i < T3270_SIZE ? pos : 0;
		break;
	}
	case T3270_BACKTAB: {
		int i;
		pos = back(t->cursor);
		if (t->is_field[pos])       /* at the start of one: the one before */
			pos = back(pos);
		for (i = 0; i < T3270_SIZE; i++) {
			if (t->is_field[pos] && !(t->text[pos] & ATTR_PROTECTED)
			    && !t->is_field[next(pos)])
				break;
			pos = back(pos);
		}
		t->cursor = i < T3270_SIZE ? next(pos) : 0;
		break;
	}
	case T3270_DELETE: delete_character(t); break;
	case T3270_INSERT: t->insert = !t->insert; break;
	case T3270_ERASE_EOF: erase_to_end(t); break;
	case T3270_ERASE_INPUT: erase_input(t); break;
	case T3270_RESET: break;
	}
}
