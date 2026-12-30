/*
 * netconsole.c - the operator's console on the network too: the first terminal
 * on the screen, seen and typed on from TN3270 programs (x3270, c3270) as well.
 *
 * The mainframe knows of one terminal only, the one on the screen (term3270.c).
 * Each program that connects here is a copy of it, and to the program this is
 * the mainframe. A copy is sent what has changed, and nothing else, so that a
 * message that comes doesn't take away what is being typed there, just as on
 * one terminal. For that, a place that the mainframe has written again counts
 * as changed, even with the same character.
 *
 * When Enter or another such key is pressed in a copy, its whole screen is read
 * back (Read Buffer). What isn't as it was sent has been typed: it is put on
 * the terminal in the same places, and the key is pressed there.
 *
 * MVS's console has no password, so this is off unless it is switched on.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <string.h>

#include "../host.h"
#include "netconsole.h"
#include "tcpip.h"
#include "terminals.h"

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

#define COPIES 4
/* More than the largest screen takes: 5 bytes for each place. */
#define SEND_BUFFER 16384
/* A program that doesn't say what it is, answer, or take what it is sent for
   so long, in seconds, is let go. */
#define PATIENCE 60.0
/* With nothing to send, this often something is, to notice one that is gone. */
#define STILL_THERE 30.0
/* The screen is sent this often at most, in seconds. */
#define PAINT_TIME 0.03

enum { IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251, SB = 250, NOP = 241, SE = 240,
       EOR = 239 };
enum { OPT_BINARY = 0, OPT_TERMINAL_TYPE = 24, OPT_EOR = 25 };
enum { T_DATA, T_IAC, T_OPTION, T_SB, T_SB_IAC };

#define ORDER_SF  0x1d
#define ORDER_SFE 0x29
#define ORDER_SA  0x28
#define ORDER_SBA 0x11
#define ORDER_IC  0x13
#define ORDER_GE  0x08
#define COMMAND_WRITE       0xf1
#define COMMAND_ERASE_WRITE 0xf5
#define COMMAND_READ_BUFFER 0xf2
#define MODIFIED 0x01               /* in a field's attribute */

static struct copy {
	int connection;                /* host_tcp's, or -1 */
	uint32_t address;

	uint8_t out[SEND_BUFFER];
	unsigned head, tail;
	double sent;                   /* when it last took something */

	/* Telnet, and the record being received. */
	int telnet;
	uint8_t command;
	uint8_t option[32];
	unsigned option_n;
	int asked;                     /* for what a 3270 needs */
	int agreed;                    /* a bit for each */
	uint8_t record[8192];
	unsigned record_n;
	int ready;
	double since;                  /* it is waited for */

	/* What it shows, but for what is being typed there. */
	uint8_t text[T3270_SIZE], is_field[T3270_SIZE];
	int all;                       /* nothing of it is known */
	unsigned writes;               /* the terminal's, up to then */
	unsigned changes, alarms;
	int cursor;
	int locked;                    /* it waits for an answer */
	double painted;

	/* The key pressed there (0: none), until the terminal takes it, and what
	   was typed. */
	uint8_t aid;
	int reading;                   /* its screen has been asked for */
	int key_cursor;
	uint8_t typed[T3270_SIZE], with[T3270_SIZE], touched[T3270_SIZE];
} copies[COPIES];

static int port, listener = -1, failed;
static char news[100];
static int news_waits;

#define SHORT_AID(a) ((a) == T3270_CLEAR || (a) == T3270_PA1 || (a) == T3270_PA2 || (a) == T3270_PA3)

static void tell(const struct copy *c, const char *what)
{
	snprintf(news, sizeof news, "Console %s from %u.%u.%u.%u", what,
	         (unsigned) (c->address >> 24), (unsigned) (c->address >> 16 & 255),
	         (unsigned) (c->address >> 8 & 255), (unsigned) (c->address & 255));
	printf("BMMainframe: %s\n", news);
	news_waits = TRUE;
}

const char *netconsole_news(void)
{
	if (!news_waits)
		return NULL;
	news_waits = FALSE;
	return news;
}

int netconsole_connections(void)
{
	int i, n = 0;
	for (i = 0; port != 0 && i < COPIES; i++)
		n += copies[i].connection >= 0;
	return n;
}

static void hang_up(struct copy *c, const char *why)
{
	if (why != NULL) {
		char text[100];
		snprintf(text, sizeof text, "BMMainframe: %s.\r\n", why);
		host_tcp_send(c->connection, text, (unsigned) strlen(text));
	}
	host_tcp_close(c->connection);
	c->connection = -1;
	if (c->ready)
		tell(c, "closed");
}

/* ---- Sending ---------------------------------------------------------------------- */

static void send_raw(struct copy *c, uint8_t b)
{
	if (c->head - c->tail < SEND_BUFFER)
		c->out[c->head++ % SEND_BUFFER] = b;
}

static void send_byte(struct copy *c, uint8_t b)
{
	send_raw(c, b);
	if (b == IAC)
		send_raw(c, IAC);
}

static void send_end(struct copy *c)
{
	send_raw(c, IAC);
	send_raw(c, EOR);
}

static void send_option(struct copy *c, uint8_t command, uint8_t option)
{
	send_raw(c, IAC);
	send_raw(c, command);
	send_raw(c, option);
}

/* The 6 bits as a graphic character (as term3270.c's code6). */
static uint8_t graphic(unsigned six)
{
	six &= 63;
	if (six == 0x21 || (six >= 0x30 && six <= 0x39))
		return (uint8_t) (six == 0x21 ? 0x61 : 0xc0 | six);
	return (uint8_t) ((six & 15) >= 1 && (six & 15) <= 9 ? 0xc0 | six : 0x40 | six);
}

static void send_address(struct copy *c, int pos)
{
	send_byte(c, ORDER_SBA);
	send_byte(c, graphic((unsigned) pos >> 6));
	send_byte(c, graphic((unsigned) pos));
}

/* Returns FALSE if the connection is gone. */
static int flush(struct copy *c)
{
	while (c->tail != c->head) {
		unsigned from = c->tail % SEND_BUFFER, count = c->head - c->tail;
		int n;
		if (count > SEND_BUFFER - from)
			count = SEND_BUFFER - from;
		n = host_tcp_send(c->connection, c->out + from, count);
		if (n < 0)
			return FALSE;
		if (n == 0)
			return host_time() < c->sent + PATIENCE;
		c->sent = host_time();
		c->tail += (unsigned) n;
	}
	return TRUE;
}

/* ---- The screen --------------------------------------------------------------------- */

static int newer(unsigned a, unsigned b)
{
	return (int) (a - b) > 0;
}

static int busy(const struct term3270 *t)
{
	return t->lock == T3270_LOCK_WAIT || t->lock == T3270_LOCK_OFF;
}

/* What is to be shown at POS. The terminal can hold codes that would be orders
   here. What was typed in the copy stays until the terminal has taken it. */
static uint8_t wanted(const struct copy *c, const struct term3270 *t, int pos)
{
	uint8_t b = t->text[pos];
	if (t->is_field[pos])
		return b;
	if (c->aid != 0 && c->typed[pos] && !(t3270_look(t, pos) & T3270_PROTECTED))
		b = c->with[pos];
	return b == 0 || b >= 0x40 || b == 0x1c || b == 0x1e ? b : 0x40;
}

static void forget_key(struct copy *c)
{
	c->aid = 0;
	memset(c->typed, 0, sizeof c->typed);
	memset(c->touched, 0, sizeof c->touched);
}

static void paint(struct copy *c, const struct term3270 *t)
{
	int all = c->all || newer(t->erased, c->writes), at = -1, pos;
	int unlock = c->locked && c->aid == 0 && !busy(t);
	int alarm = t->alarms != c->alarms && !c->all;
	uint8_t control = 0x40;
	if (unlock)
		control |= 0x02;
	if (alarm)
		control |= 0x04;
	send_byte(c, all ? COMMAND_ERASE_WRITE : COMMAND_WRITE);
	send_byte(c, control | 0x80);
	for (pos = 0; pos < T3270_SIZE; pos++) {
		uint8_t b = wanted(c, t, pos), field = t->is_field[pos];
		if (all ? b == 0 && !field
		        : b == c->text[pos] && field == c->is_field[pos] && !newer(t->written[pos], c->writes))
			;
		else {
			if (at != pos)
				send_address(c, pos);
			if (field) {
				send_byte(c, ORDER_SF);
				send_byte(c, graphic(b));
			} else {
				send_byte(c, b);
			}
			at = pos + 1;
		}
		c->text[pos] = b;
		c->is_field[pos] = field;
	}
	if (c->aid == 0 && (all || c->cursor != t->cursor || newer(t->cursor_written, c->writes))) {
		send_address(c, t->cursor);
		send_byte(c, ORDER_IC);
		c->cursor = t->cursor;
	}
	send_end(c);
	if (unlock)
		c->locked = FALSE;
	c->all = FALSE;
	c->writes = t->writes;
	c->changes = t->changes;
	c->alarms = t->alarms;
	c->painted = host_time();
}

/* ---- What is typed there -------------------------------------------------------------- */

static int decode_address(const uint8_t *p)
{
	int a = (p[0] & 0xc0) == 0 ? (p[0] << 8) | p[1] : ((p[0] & 0x3f) << 6) | (p[1] & 0x3f);
	return a < T3270_SIZE ? a : 0;
}

/* A key was pressed: which, and the fields that were typed in. */
static void got_key(struct copy *c)
{
	const uint8_t *r = c->record;
	unsigned n = c->record_n, i;
	int f;
	for (f = 1; f <= 24 && t3270_pf(f) != r[0]; f++)
		;
	c->locked = TRUE;
	if (f > 24 && r[0] != T3270_ENTER && !SHORT_AID(r[0]))
		return;                    /* unlocked with the next picture */
	c->aid = r[0];
	if (r[0] == T3270_CLEAR) {
		forget_key(c);
		c->aid = T3270_CLEAR;
		memset(c->text, 0, sizeof c->text);
		memset(c->is_field, 0, sizeof c->is_field);
	}
	if (SHORT_AID(r[0]) || n < 3)
		return;
	c->key_cursor = decode_address(r + 1);
	for (i = 3; i < n; i++)
		if (r[i] == ORDER_SBA && i + 2 < n) {
			int pos = decode_address(r + i + 1);
			c->touched[pos > 0 ? pos - 1 : T3270_SIZE - 1] = TRUE;
			i += 2;
		} else if (r[i] == ORDER_GE) {
			i++;
		}
	if (!c->reading) {
		send_byte(c, COMMAND_READ_BUFFER);
		send_end(c);
		c->reading = TRUE;
		c->since = host_time();
	}
}

/* Its whole screen, if the record is one: FALSE if not. */
static int got_screen(struct copy *c)
{
	static uint8_t text[T3270_SIZE], is_field[T3270_SIZE];
	const uint8_t *r = c->record;
	unsigned n = c->record_n, i = 3;
	int pos = 0;
	while (i < n) {
		uint8_t b = r[i++], field = FALSE;
		if (b == ORDER_SF && i < n) {
			field = TRUE;
			b = r[i++] & 0x3f;
		} else if (b == ORDER_SFE && i < n) {
			unsigned pairs = r[i++];
			field = TRUE;
			for (b = 0; pairs > 0 && i + 1 < n; pairs--, i += 2)
				if (r[i] == 0xc0)
					b = r[i + 1] & 0x3f;
		} else if (b == ORDER_SA && i + 1 < n) {
			i += 2;
			continue;
		} else if (b == ORDER_GE && i < n) {
			b = r[i++];
		}
		if (pos == T3270_SIZE)
			return FALSE;
		text[pos] = b;
		is_field[pos++] = field;
	}
	if (pos != T3270_SIZE)
		return FALSE;
	c->reading = FALSE;
	for (pos = 0; pos < T3270_SIZE; pos++) {
		if (c->is_field[pos] != is_field[pos]) {
			c->all = TRUE;             /* it isn't what it was sent */
		} else if (is_field[pos]) {
			if (c->touched[pos])
				c->text[pos] |= MODIFIED;
		} else if (c->text[pos] != text[pos]) {
			c->typed[pos] = TRUE;
			c->with[pos] = c->text[pos] = text[pos];
		}
	}
	c->cursor = c->key_cursor;
	if (c->aid == 0)
		forget_key(c);             /* there is another system now */
	return TRUE;
}

/* Presses the key on the terminal, which is ready for it. */
static void press(struct copy *c, struct term3270 *t)
{
	uint8_t aid = c->aid;
	int pos;
	if (t->lock != T3270_UNLOCKED)
		t3270_press(t, T3270_RESET);   /* a mistake at the terminal itself */
	if (!SHORT_AID(aid)) {
		for (pos = 0; pos < T3270_SIZE; pos++) {
			if (c->typed[pos])
				t3270_put_typed(t, pos, c->with[pos]);
			if (c->touched[pos] && t->is_field[pos])
				t3270_touch(t, pos + 1 < T3270_SIZE ? pos + 1 : 0);
		}
		t->cursor = c->key_cursor;
	}
	forget_key(c);
	t3270_send_aid(t, aid);
}

/* ---- Telnet --------------------------------------------------------------------------- */

static void got_option(struct copy *c, uint8_t option)
{
	int bit = -1;
	if (option == OPT_TERMINAL_TYPE) {
		static const uint8_t which[] = {IAC, SB, OPT_TERMINAL_TYPE, 1, IAC, SE};
		unsigned i;
		if (c->command == WILL && !c->asked)
			for (i = 0; i < sizeof which; i++)
				send_raw(c, which[i]);
		else if (c->command == WONT)
			hang_up(c, "this is for a 3270 terminal program, such as c3270");
		return;
	}
	if (option == OPT_EOR)
		bit = 0;
	else if (option == OPT_BINARY)
		bit = 2;
	if (c->command == WILL || c->command == DO) {
		if (c->command == DO)
			bit += bit >= 0;
		if (bit < 0 || !c->asked)
			send_option(c, c->command == WILL ? DONT : WONT, option);
		else
			c->agreed |= 1 << bit;
	} else if (bit >= 0) {
		hang_up(c, "this is for a 3270 terminal program, such as c3270");
		return;
	}
	if (c->agreed == 15 && !c->ready) {
		c->ready = c->all = c->locked = TRUE;
		tell(c, "opened");
	}
}

static void got_type(struct copy *c)
{
	if (c->option_n < 2 || c->option[0] != OPT_TERMINAL_TYPE || c->option[1] != 0 || c->asked)
		return;
	if (c->option_n < 6 || memcmp(c->option + 2, "IBM-", 4) != 0) {
		hang_up(c, "this is for a 3270 terminal program, such as c3270");
		return;
	}
	c->asked = TRUE;
	send_option(c, DO, OPT_EOR);
	send_option(c, WILL, OPT_EOR);
	send_option(c, DO, OPT_BINARY);
	send_option(c, WILL, OPT_BINARY);
}

static void got_record(struct copy *c)
{
	if (c->ready && c->record_n > 0 && c->record_n < sizeof c->record
	    && !(c->reading && got_screen(c)))
		got_key(c);
	c->record_n = 0;
}

static void got_byte(struct copy *c, uint8_t b)
{
	switch (c->telnet) {
	case T_DATA:
		if (b == IAC)
			c->telnet = T_IAC;
		else if (c->record_n < sizeof c->record)
			c->record[c->record_n++] = b;
		break;
	case T_IAC:
		c->telnet = T_DATA;
		switch (b) {
		case IAC:
			if (c->record_n < sizeof c->record)
				c->record[c->record_n++] = b;
			break;
		case EOR:
			got_record(c);
			break;
		case SB:
			c->option_n = 0;
			c->telnet = T_SB;
			break;
		case DO: case DONT: case WILL: case WONT:
			c->command = b;
			c->telnet = T_OPTION;
			break;
		}
		break;
	case T_OPTION:
		c->telnet = T_DATA;
		got_option(c, b);
		break;
	case T_SB:
		if (b == IAC)
			c->telnet = T_SB_IAC;
		else if (c->option_n < sizeof c->option)
			c->option[c->option_n++] = b;
		break;
	case T_SB_IAC:
		c->telnet = T_SB;
		if (b == SE) {
			c->telnet = T_DATA;
			got_type(c);
		}
		break;
	}
}

/* ---- Connections ------------------------------------------------------------------------ */

static void take(int connection, uint32_t address)
{
	int i;
	double now = host_time();
	for (i = 0; i < COPIES && copies[i].connection >= 0; i++)
		;
	if (i == COPIES || terminal(0) == NULL) {
		static const char full[] = "BMMainframe: the console is open too many times.\r\n";
		static const char none[] = "BMMainframe: there is no terminal on the screen.\r\n";
		if (i == COPIES)
			host_tcp_send(connection, full, sizeof full - 1);
		else
			host_tcp_send(connection, none, sizeof none - 1);
		host_tcp_close(connection);
		return;
	}
	memset(&copies[i], 0, sizeof copies[i]);
	copies[i].connection = connection;
	copies[i].address = address;
	copies[i].sent = copies[i].since = now;
	send_option(&copies[i], DO, OPT_TERMINAL_TYPE);
}

static void serve(struct copy *c)
{
	uint8_t buffer[512];
	struct term3270 *t = terminal(0);
	double now = host_time();
	int n = host_tcp_recv(c->connection, buffer, sizeof buffer), i;
	for (i = 0; i < n && c->connection >= 0; i++)
		got_byte(c, buffer[i]);
	if (c->connection < 0)
		return;
	if (n < 0 || t == NULL || ((!c->ready || c->reading) && now > c->since + PATIENCE)) {
		hang_up(c, NULL);
		return;
	}
	if (c->ready && !c->reading) {
		/* A new screen: what was typed was for the old one. */
		if (c->aid != 0 && newer(t->erased, c->writes))
			forget_key(c);
		if (c->aid != 0 && !busy(t))
			press(c, t);
		if (c->head == c->tail && now >= c->painted + PAINT_TIME
		    && (c->all || c->changes != t->changes || c->writes != t->writes || c->alarms != t->alarms
		        || (c->aid == 0 && c->cursor != t->cursor)
		        || (c->locked && c->aid == 0 && !busy(t))))
			paint(c, t);
	}
	if (c->head == c->tail && now > c->sent + STILL_THERE) {
		send_raw(c, IAC);
		send_raw(c, NOP);
	}
	if (c->head != c->tail && !flush(c))
		hang_up(c, NULL);
}

void netconsole_start(int new_port)
{
	static int made;
	int i;
	for (i = 0; i < COPIES; i++) {
		struct copy *c = &copies[i];
		if (!made)
			c->connection = -1;
		if (c->connection >= 0 && new_port != port)
			hang_up(c, NULL);
		c->all = c->locked = TRUE;
		forget_key(c);
	}
	made = TRUE;
	if (new_port != port && listener >= 0) {
		host_tcp_close_port(listener);
		listener = -1;
	}
	port = new_port;
	failed = FALSE;
	tcpip_keep_port(4, port);
}

void netconsole_network(void)
{
	uint32_t address;
	int i, from;
	if (port == 0)
		return;
	if (listener < 0 && !failed) {
		int l = host_tcp_open_port(port);
		if (l == -1)
			return;                /* no network yet */
		if (l < 0) {
			printf("BMMainframe: the console can't listen on port %d\n", port);
			failed = TRUE;
			return;
		}
		listener = l;
		printf("BMMainframe: the console is on the network, port %d\n", port);
	}
	if (listener >= 0 && (i = host_tcp_port_accept(listener, &address, &from)) >= 0)
		take(i, address);
	for (i = 0; i < COPIES; i++)
		if (copies[i].connection >= 0)
			serve(&copies[i]);
}
