/*
 * netconsole_test.c - the console on the network alone (src/port/netconsole.c),
 * against programs made here: the mainframe writes at random, somebody types
 * at the terminal, and others in the copies, all at once.
 *
 * The programs are 3270s of their own (term3270.c, which netconsole.c doesn't
 * use for its copies), at the far end of connections that take and give any
 * number of bytes at a time.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/host.h"
#include "../../src/port/netconsole.h"
#include "../../src/port/tcpip.h"
#include "../../src/port/terminals.h"

#define PROGRAMS 4
#define PIPE 65536

static struct term3270 console;
static double now;
static unsigned wrong, checks;

/* ---- The network ---- */

struct pipe {
	uint8_t data[PIPE];
	unsigned head, tail;
};
static struct program {
	struct term3270 t;
	struct pipe to, from;
	int open, waiting, closed;
	int plain;                     /* no 3270 */
	int stuck;
	char text[200];
	unsigned text_n;
} programs[PROGRAMS + 1];

static unsigned put(struct pipe *p, const uint8_t *data, unsigned n)
{
	unsigned i;
	for (i = 0; i < n && p->head - p->tail < PIPE; i++)
		p->data[p->head++ % PIPE] = data[i];
	return i;
}

static unsigned get(struct pipe *p, uint8_t *data, unsigned n)
{
	unsigned i;
	for (i = 0; i < n && p->tail != p->head; i++)
		data[i] = p->data[p->tail++ % PIPE];
	return i;
}

double host_time(void) { return now; }
int host_tcp_open_port(int port) { return port == 3271 ? 0 : -2; }
void host_tcp_close_port(int listener) { (void) listener; }
void tcpip_keep_port(int n, int port) { (void) n; (void) port; }

int host_tcp_port_accept(int listener, uint32_t *address, int *port)
{
	int i;
	(void) listener;
	for (i = 0; i <= PROGRAMS; i++)
		if (programs[i].waiting) {
			programs[i].waiting = 0;
			programs[i].open = 1;
			*address = 0x7f000001;
			*port = i;
			return i;
		}
	return -1;
}

int host_tcp_recv(int c, void *buffer, unsigned size)
{
	if (programs[c].closed)
		return -1;
	if (rand() % 3 == 0)
		size = 1 + (unsigned) rand() % 7;
	return (int) get(&programs[c].from, buffer, size);
}

int host_tcp_send(int c, const void *buffer, unsigned size)
{
	if (programs[c].closed)
		return -1;
	if (programs[c].stuck)
		return 0;
	if (size > 100 && rand() % 3 == 0)
		size = (unsigned) rand() % 100;
	return (int) put(&programs[c].to, buffer, size);
}

void host_tcp_close(int c) { programs[c].open = 0; }

/* ---- The terminal ---- */

static uint8_t sent[8192];
static unsigned sent_n, sends;
static int from_console(void *arg, const uint8_t *data, unsigned n)
{
	(void) arg;
	memcpy(sent, data, n);
	sent_n = n;
	sends++;
	return 1;
}

struct term3270 *terminal(int n) { return n == 0 ? &console : NULL; }

static void record(struct term3270 *t, const uint8_t *data, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++) {
		t3270_receive(t, data[i]);
		if (data[i] == 255)
			t3270_receive(t, 255);
	}
	t3270_receive(t, 255);
	t3270_receive(t, 239);
}

/* ---- The programs ---- */

static int from_program(void *arg, const uint8_t *data, unsigned n)
{
	return put(&((struct program *) arg)->from, data, n) == n;
}

static void connect_program(int i)
{
	struct program *p = &programs[i];
	memset(p, 0, sizeof *p);
	p->waiting = 1;
	t3270_init(&p->t, from_program, p);
}

static void turn(void)
{
	int i;
	now += 0.004;
	netconsole_network();
	for (i = 0; i <= PROGRAMS; i++) {
		struct program *p = &programs[i];
		uint8_t b;
		unsigned n = rand() % 4 == 0 ? (unsigned) rand() % 50 : PIPE;
		while (n-- > 0 && get(&p->to, &b, 1)) {
			if (p->plain || !p->open) {
				if (p->text_n + 1 < sizeof p->text)
					p->text[p->text_n++] = (char) b;
			} else {
				t3270_receive(&p->t, b);
			}
		}
	}
}

static void turns(int n)
{
	while (n-- > 0)
		turn();
}

static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		if (wrong++ < 20)
			printf("wrong: %s\n", what);
	}
}

/* Attributes without "modified": a program knows what was typed there first. */
static int same(const struct term3270 *a, const struct term3270 *b, int cursor)
{
	int i;
	for (i = 0; i < T3270_SIZE; i++)
		if (a->is_field[i] != b->is_field[i]
		    || ((a->text[i] ^ b->text[i]) & (a->is_field[i] ? 0x3e : 0xff)) != 0)
			return 0;
	return !cursor || a->cursor == b->cursor;
}

/* ---- What the mainframe writes ---- */

static void sba(uint8_t *out, unsigned *n, int pos)
{
	out[(*n)++] = 0x11;
	out[(*n)++] = (uint8_t) (pos >> 8);
	out[(*n)++] = (uint8_t) pos;
}

static void random_write(int answer)
{
	uint8_t out[8192];
	unsigned n = 0;
	int k = rand() % 12, orders = rand() % 30;
	if (k == 0) {
		out[n++] = 0x6f;
		record(&console, out, n);
		return;
	}
	out[n++] = k == 1 ? 0xf5 : 0xf1;
	out[n++] = (uint8_t) (0xc0 | (answer ? 2 : 0) | (rand() % 6 == 0) | (rand() % 9 == 0 ? 4 : 0));
	while (orders-- > 0) {
		int pos = rand() % T3270_SIZE, i;
		switch (rand() % 8) {
		case 0: out[n++] = 0x13; break;
		case 1: out[n++] = 0x1d; out[n++] = (uint8_t) (0xc0 | (rand() & 0x3d)); break;
		case 2: out[n++] = 0x05; break;
		case 3: out[n++] = 0x3c; out[n++] = (uint8_t) (pos >> 8); out[n++] = (uint8_t) pos;
			out[n++] = rand() % 2 ? 0 : 0x5c; break;
		case 4: if (rand() % 4 == 0) { out[n++] = 0x12; out[n++] = (uint8_t) (pos >> 8); out[n++] = (uint8_t) pos; } break;
		case 5: out[n++] = 0x08; out[n++] = (uint8_t) rand(); break;    /* any code */
		default:
			sba(out, &n, pos);
			for (i = rand() % 40; i > 0; i--)
				out[n++] = (uint8_t) (0x40 + rand() % 0xc0);
		}
	}
	record(&console, out, n);
}

static void random_typing(struct term3270 *t)
{
	int n = rand() % 6;
	if (t->lock != T3270_UNLOCKED && t->lock != T3270_LOCK_WAIT && t->lock != T3270_LOCK_OFF)
		t3270_press(t, T3270_RESET);
	while (n-- > 0) {
		if (rand() % 4 == 0)
			t3270_press(t, (enum t3270_key) (rand() % (T3270_RESET + 1)));
		else
			t3270_type(t, (uint8_t) (0x81 + rand() % 9));
	}
}

static void random_key(struct term3270 *t)
{
	static const uint8_t keys[] = {T3270_ENTER, T3270_ENTER, T3270_ENTER, T3270_CLEAR, T3270_PA1, 0xf3, 0x4c};
	t3270_send_aid(t, keys[rand() % (int) sizeof keys]);
}

/* A screen as MVS's console has it: messages, and a line to type in. */
#define LINE (22 * 80)
static void console_screen(void)
{
	uint8_t out[100];
	unsigned n = 0;
	out[n++] = 0xf5; out[n++] = 0xc2;
	sba(out, &n, 0); out[n++] = 0x1d; out[n++] = 0x60;
	sba(out, &n, LINE); out[n++] = 0x1d; out[n++] = 0x40; out[n++] = 0x13;
	sba(out, &n, LINE + 79); out[n++] = 0x1d; out[n++] = 0x60;
	record(&console, out, n);
}

static void message(int row, const char *text, int unlock)
{
	uint8_t out[200];
	unsigned n = 0;
	out[n++] = 0xf1; out[n++] = unlock ? 0xc2 : 0xc0;
	sba(out, &n, row * 80 + 1);
	while (*text != '\0')
		out[n++] = t3270_from_ascii(*text++);
	if (unlock) {
		int i;
		sba(out, &n, LINE + 1);
		out[n++] = 0x13;
		for (i = 0; i < 78; i++)
			out[n++] = 0;
	}
	record(&console, out, n);
}

static void type(struct term3270 *t, const char *text)
{
	while (*text != '\0')
		t3270_type(t, t3270_from_ascii(*text++));
}

static int shows(const struct term3270 *t, int row, const char *text)
{
	char line[81];
	t3270_line(t, row, line);
	return strcmp(line[0] == ' ' ? line + 1 : line, text) == 0;
}

/* What the console sent last was Enter with TEXT in the line. */
static int entered(const char *text)
{
	unsigned i, n = (unsigned) strlen(text);
	if (sent_n != 6 + n + 2 || sent[0] != T3270_ENTER || sent[3] != 0x11)
		return 0;
	for (i = 0; i < n; i++)
		if (sent[6 + i] != t3270_from_ascii(text[i]))
			return 0;
	return 1;
}

static void by_hand(void)
{
	struct term3270 *a = &programs[0].t, *b = &programs[1].t;
	unsigned before;
	int i;

	connect_program(0);
	turns(100);
	check(programs[0].open && a->lock == T3270_LOCK_WAIT, "connected before the mainframe has written");
	console_screen();
	connect_program(1);
	turns(100);
	check(same(a, &console, 1) && same(b, &console, 1), "the same screen in both");
	check(a->lock == T3270_UNLOCKED && b->lock == T3270_UNLOCKED, "unlocked in both");

	/* A message that comes while something is typed. */
	type(a, "d a,l");
	message(3, "IEF403I JOB STARTED", 0);
	turns(100);
	check(shows(a, 22, "d a,l") && shows(a, 3, "IEF403I JOB STARTED"), "a message doesn't take typing away");
	check(a->cursor == LINE + 6, "nor the cursor");
	check(shows(&console, 22, ""), "typing is seen elsewhere only with Enter");
	t3270_send_aid(a, T3270_ENTER);
	turns(100);
	check(entered("d a,l"), "Enter in a copy sends what was typed");
	check(shows(b, 22, "d a,l") && shows(&console, 22, "d a,l"), "and it is seen everywhere");
	check(a->lock == T3270_LOCK_WAIT, "locked until the answer");
	message(4, "IEE104I ACTIVITY", 1);
	turns(100);
	check(a->lock == T3270_UNLOCKED && shows(a, 22, "") && a->cursor == LINE + 1, "the answer empties the line");
	check(same(a, &console, 1) && same(b, &console, 1), "in both");

	/* Typed at the terminal itself. */
	type(&console, "d t");
	turns(100);
	check(shows(a, 22, "d t") && a->cursor == LINE + 4, "typing at the terminal is seen in the copies");
	/* Enter there, and in a copy before the answer. */
	t3270_send_aid(&console, T3270_ENTER);
	type(a, "x");
	t3270_send_aid(a, T3270_ENTER);
	before = sends;
	turns(100);
	check(sends == before, "a key waits until the mainframe is ready");
	message(5, "IEE136I TIME", 1);
	turns(100);
	check(sends == before + 1 && entered("x"), "and is sent then");
	message(6, "IEE305I X", 1);
	turns(100);

	/* Text with gaps, over a terminal where a mistake was made. */
	console.cursor = 5;
	type(&console, "q");
	check(console.lock == T3270_LOCK_PROTECTED, "(a mistake)");
	turns(100);
	a->cursor = LINE + 1;
	type(a, "ab");
	t3270_press(a, T3270_RIGHT);
	type(a, "c");
	t3270_send_aid(a, t3270_pf(1));
	turns(100);
	check(sent[0] == 0xf1 && console.text[LINE + 1] == 0x81 && console.text[LINE + 3] == 0
	      && console.text[LINE + 4] == 0x83, "each character is where it was typed");
	message(7, "M", 1);
	turns(100);

	/* A new screen while something waits. */
	t3270_send_aid(&console, T3270_ENTER);
	type(b, "old");
	t3270_send_aid(b, T3270_ENTER);
	turns(100);
	before = sends;
	console_screen();
	turns(100);
	check(sends == before && b->lock == T3270_UNLOCKED && same(b, &console, 1), "a key for the old screen isn't sent to a new one");

	t3270_send_aid(b, T3270_CLEAR);
	turns(100);
	check(sent[0] == T3270_CLEAR && sent_n == 3 && console.text[0] == 0 && !console.is_field[0], "Clear");
	console_screen();
	turns(100);

	/* The mainframe empties a line that is empty: half-typed text goes, and the
	   cursor goes back, as on one terminal. */
	type(a, "half");
	message(8, "M", 1);
	turns(100);
	check(shows(a, 22, "") && a->cursor == LINE + 1, "a line that is written again is as the mainframe wrote it");

	/* Something waits while messages come: it is still seen. */
	t3270_send_aid(&console, T3270_ENTER);
	turns(20);
	type(b, "wait");
	t3270_send_aid(b, T3270_ENTER);
	turns(50);
	message(9, "MORE", 0);
	turns(50);
	check(shows(b, 22, "wait") && shows(b, 9, "MORE"), "typing that waits stays in sight");
	/* Another system before it could be sent. */
	type(a, "zzzzz");
	t3270_send_aid(a, T3270_ENTER);
	for (i = 0; i < 100 && programs[0].from.head - programs[0].from.tail < 1000; i++)
		turn();                    /* its screen is on the way */
	check(i < 100, "a copy is asked for its screen");
	t3270_init(&console, from_console, NULL);
	netconsole_start(3271);
	console_screen();
	turns(100);
	type(a, "new");
	t3270_send_aid(a, T3270_ENTER);
	turns(100);
	check(entered("new"), "nothing of it goes to another system");
	message(9, "M", 1);
	turns(100);

	/* As it was: the field was typed in all the same. */
	{
		static const uint8_t full[] = {0xf5, 0xc2, 0x1d, 0x40, 0x13, 0x81, 0x82, 0x1d, 0x60};
		/* Codes that a character set order lets by, and are orders. */
		static const uint8_t codes[] = {0xf1, 0xc2, 0x11, 1, 0, 0x08, 0x11, 0x08, 0x1d, 0x08, 0x13, 0x08, 0x3c, 0xc1};
		record(&console, full, sizeof full);
		turns(100);
		type(a, "a");
		t3270_send_aid(a, T3270_ENTER);
		turns(100);
		check(sent_n == 10 && sent[6] == 0x81 && sent[7] == 0x82, "the same typed again is sent");
		record(&console, codes, sizeof codes);
		turns(100);
		check(a->text[256] == 0x40 && a->text[259] == 0x40 && a->text[260] == 0xc1 && !a->is_field[257]
		      && a->text[1] == 0x81, "codes that would be orders are blanks in a copy");
		console_screen();
		turns(100);
	}

	/* Those that aren't let in, or go. */
	connect_program(2);
	connect_program(3);
	turns(100);
	check(netconsole_connections() == 4, "four at once");
	connect_program(4);
	turns(100);
	check(!programs[4].open && strstr(programs[4].text, "too many") != NULL, "a fifth is told so");
	programs[3].closed = 1;
	turns(10);
	check(netconsole_connections() == 3, "one goes");
	connect_program(4);
	programs[4].plain = 1;
	put(&programs[4].from, (const uint8_t *) "\xff\xfc\x18", 3);
	turns(100);
	check(!programs[4].open && strstr(programs[4].text, "3270") != NULL, "a program that is no 3270");
	connect_program(4);
	programs[4].plain = 1;
	put(&programs[4].from, (const uint8_t *) "GET / HTTP/1.1\r\n\r\n", 18);
	turns(100);
	check(programs[4].open, "one that says nothing");
	turns(16000);
	check(!programs[4].open, "is let go in the end");
	check(netconsole_connections() == 3, "but not the others");
	programs[2].stuck = 1;
	for (i = 0; i < 20; i++) {
		message(8 + i % 10, "MESSAGE", 0);
		turns(1500);
	}
	check(netconsole_connections() == 2, "one that takes nothing is let go");

	/* Another system. */
	t3270_init(&console, from_console, NULL);
	netconsole_start(3271);
	turns(100);
	check(same(a, &console, 0) && netconsole_connections() == 2, "another system: the copies stay");
	console_screen();
	turns(100);
	check(same(a, &console, 1) && a->lock == T3270_UNLOCKED, "and show it");
	netconsole_start(0);
	turns(10);
	check(netconsole_connections() == 0 && !programs[0].open, "switched off");
	netconsole_start(3271);
}

/* Everything at once, and in the end all show the same. */
static void at_random(unsigned seed)
{
	int step, i, tries;
	srand(seed);
	t3270_init(&console, from_console, NULL);
	netconsole_start(0);
	netconsole_start(3271);
	for (i = 0; i < 3; i++)
		connect_program(i);
	for (step = 0; step < 400; step++) {
		int who = rand() % 4;
		struct term3270 *t = who == 3 ? &console : &programs[who].t;
		switch (rand() % 5) {
		case 0: random_write(rand() % 2); break;
		case 1: case 2: random_typing(t); break;
		case 3: random_key(t); break;
		default: break;
		}
		turns(rand() % 20);
		if (console.lock == T3270_LOCK_WAIT && rand() % 3 == 0)
			random_write(1);
	}
	/* Whatever still waits is answered; then every place is written, as
	   half-typed text would stay. */
	for (tries = 0; tries < 20; tries++) {
		static const uint8_t unlock[] = {0xf1, 0xc2};
		record(&console, unlock, sizeof unlock);
		turns(100);
	}
	check(console.lock != T3270_LOCK_WAIT, "nothing waits in the end");
	for (i = 0; i < 3; i++)
		check(programs[i].open && programs[i].t.lock != T3270_LOCK_WAIT, "no copy stays locked");
	/* With nothing half-typed, a key makes the copy what the terminal is. */
	for (i = 0; i < 3; i++) {
		static const uint8_t unlock[] = {0xf1, 0xc2};
		t3270_press(&programs[i].t, T3270_RESET);
		t3270_send_aid(&programs[i].t, 0xf5);
		turns(100);
		check(sent[0] == 0xf5, "a key arrives");
		record(&console, unlock, sizeof unlock);
		turns(100);
	}
	for (i = 0; i < 3; i++) {
		/* The terminal may hold codes that a copy isn't sent. */
		int pos;
		for (pos = 0; pos < T3270_SIZE; pos++) {
			uint8_t b = console.text[pos];
			if (!console.is_field[pos] && b > 0 && b < 0x40 && b != 0x1c && b != 0x1e
			    && programs[i].t.text[pos] == 0x40)
				programs[i].t.text[pos] = b;
		}
		check(same(&programs[i].t, &console, 1), "all show the same in the end");
	}
}

int main(int argc, char **argv)
{
	unsigned seed, runs = argc > 1 ? (unsigned) atoi(argv[1]) : 40;
	t3270_init(&console, from_console, NULL);
	netconsole_start(3271);
	by_hand();
	for (seed = 1; seed <= runs; seed++)
		at_random(seed);
	printf("%u wrong of %u\n", wrong, checks);
	return wrong != 0;
}
