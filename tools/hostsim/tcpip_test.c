/*
 * tcpip_test.c - the calls of src/port/tcpip.c alone, against a network that
 * does what it is told: what TK5's servers don't show.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <string.h>

#include "../../src/host.h"
#include "../../src/port/tcpip.h"

/* ---- The network ---- */

static double now = 100.0;
static int net_up = 1, port_open, port_waiting, port_result = 5, connect_result = 3, resolves;
static int closed, ended, broken, takes = 1 << 30;
static char to_read[100000], sent[200000];
static unsigned read_n, read_at, sent_n;
static void (*job)(void *);
static void *job_arg;

double host_time(void) { return now; }
int host_network_address(char *a, unsigned n)
{
	if (net_up)
		snprintf(a, n, "192.168.1.2");
	return net_up;
}
int host_run_in_background(void (*fn)(void *arg), void *arg) { job = fn; job_arg = arg; return 1; }
int host_tcp_connect(const char *h, const char *p)
{
	return strcmp(h, "10.0.0.7") == 0 && strcmp(p, "21") == 0 ? connect_result : -1;
}
int host_tcp_recv(int c, void *b, unsigned n)
{
	(void) c;
	if (n > read_n - read_at)
		n = read_n - read_at;
	memcpy(b, to_read + read_at, n);
	read_at += n;
	return n > 0 ? (int) n : ended || broken ? -1 : 0;
}
int host_tcp_send(int c, const void *b, unsigned n)
{
	(void) c;
	if (broken)
		return -1;
	if ((int) n > takes)
		n = (unsigned) takes;
	takes -= (int) n;
	memcpy(sent + sent_n, b, n);
	sent_n += n;
	return (int) n;
}
int host_tcp_ended(int c) { (void) c; return ended; }
void host_tcp_close(int c) { (void) c; closed++; }
int host_tcp_open_port(int port) { port_open = port; return port_result; }
int host_tcp_port_accept(int l, uint32_t *a, int *p)
{
	(void) l;
	if (port_waiting == 0)
		return -1;
	port_waiting--;
	*a = 0x0a000009;
	*p = 1234;
	return 9;
}
void host_tcp_close_port(int l) { (void) l; port_open = 0; }
int host_tcp_resolve(const char *n, uint32_t *a)
{
	resolves++;
	*a = 0x01020304;
	return strcmp(n, "www.example.com") == 0;
}

/* ---- The program ---- */

static int wrong;
static uint8_t in[70000], out[TCPIP_DATA];
static unsigned out_n;
static uint32_t task = 1;

#define CHECK(what) check((what), #what, __LINE__)
static void check(int ok, const char *what, int line)
{
	if (!ok) {
		printf("line %d: %s\n", line, what);
		wrong++;
	}
}

#define AGAIN (-1000)
static int call(uint32_t r7, uint32_t r8, uint32_t r9, uint32_t n)
{
	uint32_t regs[16] = {0};
	const uint8_t *answer;
	int wants;
	regs[1] = n;
	regs[7] = r7;
	regs[8] = r8;
	regs[9] = r9;
	wants = sim_tcpip_wants(regs);
	if (wants < 0)
		return AGAIN;
	CHECK((unsigned) wants <= n);
	if (!sim_tcpip_request(regs, 7, task, in, (unsigned) wants))
		return AGAIN;
	CHECK(regs[15] == 0 && regs[7] == r7 && regs[8] == r8 && regs[9] == r9);
	/* A page fault: the answer is asked for twice. */
	out_n = sim_tcpip_answer(regs, &answer);
	CHECK(out_n == sim_tcpip_answer(regs, &answer) && out_n == regs[1]);
	memcpy(out, answer, out_n);
	sim_tcpip_done(regs);
	CHECK(sim_tcpip_answer(regs, &answer) == 0);
	return (int) regs[4];
}

static int error_of(int s) { return call(2, (uint32_t) s, 0, 0); }
static int new_socket(void) { return call(5, 2 << 16 | 1, 0, 0); }
static void set(int s) { memset(in, 0, 128); in[s / 32 * 4 + 3 - s % 32 / 8] = (uint8_t) (1 << s % 8); }
static int is_set(int s) { return out[s / 32 * 4 + 3 - s % 32 / 8] >> (s % 8) & 1; }
static void run_job(void) { void (*fn)(void *) = job; job = NULL; fn(job_arg); tcpip_network(); }

int main(void)
{
	int s, a, i, key;
	tcpip_allow(1, 80, 3270);
	CHECK(sim_tcpip_on() && call(1, 0, 0, 0) == 0);

	/* What isn't there */
	CHECK(call(5, 2 << 16 | 2, 0, 0) == -1 && call(3, 0, 0, 0) == 44);
	CHECK(call(13, 0, 0, 0) == -1 && call(10, 77, 0, 5) == -1 && call(11, 0xffffffff, 0, 5) == -1);
	CHECK(call(12, 9, 0, 0) == -1 && call(16, 5, 0, 0) == -1 && error_of(5) == 38);

	/* Listening, before the network is up too */
	net_up = 0;
	s = new_socket();
	CHECK(s == 1 && call((uint32_t) s << 16 | 6, 0, 80, 0) == -1 && error_of(s) == 48);
	CHECK(call((uint32_t) s << 16 | 6, 0, 8080, 0) == 0 && call(8, (uint32_t) s, 5, 0) == 0);
	a = new_socket();
	CHECK(call((uint32_t) a << 16 | 6, 0, 8080, 0) == -1 && error_of(a) == 48);
	CHECK(call(12, (uint32_t) a, 0, 0) == 0);
	tcpip_network();
	CHECK(port_open == 0);
	net_up = 1;
	tcpip_network();
	CHECK(port_open == 8080 && call(9, (uint32_t) s, 0, 0) == -2);
	CHECK(call((uint32_t) s << 16 | 15, 1, 1, 0) == 0 && call(9, (uint32_t) s, 0, 0) == -1 && error_of(s) == 35);

	/* select(), by two tasks with the same highest socket, one ending first */
	key = s << 16 | 17;
	CHECK(call((uint32_t) key, 0, 2, 0) == 0);
	set(s);
	CHECK(call((uint32_t) key, 1, 2, 4) == 0 && call((uint32_t) key, 4, 2, 0) == -2);
	task = 2;
	CHECK(call((uint32_t) key, 0, 2, 0) == 0 && call((uint32_t) key, 8, 2, 0) == 0);
	task = 1;
	port_waiting = 1;
	tcpip_network();
	CHECK(call((uint32_t) key, 4, 2, 0) == 1 && call((uint32_t) key, 5, 2, 0) == 0 && out_n == 4 && is_set(s));
	CHECK(call((uint32_t) key, 6, 2, 0) == 0 && out_n == 0 && call((uint32_t) key, 8, 2, 0) == 0);
	CHECK(call(16, 2, 0, 0) == -1);         /* not the program's yet */
	a = call(9, (uint32_t) s, 0, 0);
	CHECK(a == 2 && out_n == 16 && memcmp(out, "\0\2\4\322\12\0\0\11", 8) == 0);
	CHECK(call(16, (uint32_t) a, 0, 0) == 0 && memcmp(out, "\0\2\37\220\300\250\1\2", 8) == 0);
	CHECK(call(19, (uint32_t) a, 0, 0) == 0 && memcmp(out, "\0\2\4\322\12\0\0\11", 8) == 0);

	/* Reading: more than the buffer holds, then the end */
	CHECK(call(11, (uint32_t) a, 100, 0) == -2);
	for (i = 0; i < (int) sizeof to_read; i++)
		to_read[i] = (char) (i * 7 + i / 256);
	read_n = 90000;
	for (i = 0; i < 90000;) {
		int k, n;
		tcpip_network();
		n = call(11, (uint32_t) a, 40000, 0);
		CHECK(n > 0 && (unsigned) n == out_n);
		if (n <= 0)
			break;
		for (k = 0; k < n; k++)
			if ((char) out[k] != to_read[i + k])
				break;
		CHECK(k == n);
		i += n;
	}
	ended = 1;
	tcpip_network();
	CHECK(call(11, (uint32_t) a, 100, 0) == 0);

	/* Sending to one that doesn't take it: waits, then says so */
	takes = 0;
	for (i = 0; i < (int) sizeof in; i++)
		in[i] = (uint8_t) (i * 3 + i / 256);
	CHECK(call(10, (uint32_t) a, 0, 0) == 0);
	CHECK(call(10, (uint32_t) a, 0, 70000) == 32768 && call(10, (uint32_t) a, 0, 32000) == 32000);
	CHECK(call(10, (uint32_t) a, 0, 1000) == AGAIN);
	now += 1.1;
	CHECK(call(10, (uint32_t) a, 0, 1000) == 768 && call(10, (uint32_t) a, 0, 1000) == -2);
	CHECK(call((uint32_t) a << 16 | 15, 1, 1, 0) == 0 && call(10, (uint32_t) a, 0, 1000) == -1 && error_of(a) == 35);
	/* Closed: what is left still goes */
	CHECK(call(12, (uint32_t) a, 0, 0) == 0 && closed == 0);
	tcpip_network();
	CHECK(closed == 0);
	takes = 1 << 30;
	tcpip_network();
	CHECK(closed == 1 && sent_n == 65536 && memcmp(sent, in, 32768) == 0 && memcmp(sent + 32768, in, 32000) == 0
	      && memcmp(sent + 64768, in, 768) == 0);

	/* A connection that breaks */
	ended = 0;
	port_waiting = 1;
	tcpip_network();
	a = call(9, (uint32_t) s, 0, 0);
	broken = 1;
	tcpip_network();
	CHECK(call(11, (uint32_t) a, 100, 0) == -1 && error_of(a) == 54);
	CHECK(call(10, (uint32_t) a, 0, 100) == -1 && error_of(a) == 54);
	broken = 0;
	CHECK(call(12, (uint32_t) a, 0, 0) == 0 && closed == 2);

	/* Connecting: waiting for it, not waiting, and in vain */
	a = new_socket();
	CHECK(call((uint32_t) a << 16 | 1 << 8 | 7, 0x0a000007, 21, 0) == -2);
	run_job();
	CHECK(call((uint32_t) a << 16 | 7, 0x0a000007, 21, 0) == 0);
	CHECK(call((uint32_t) a << 16 | 7, 0x0a000007, 21, 0) == -1 && error_of(a) == 56);
	call(12, (uint32_t) a, 0, 0);
	a = new_socket();
	CHECK(call((uint32_t) a << 16 | 15, 1, 1, 0) == 0);
	CHECK(call((uint32_t) a << 16 | 7, 0x0a000008, 21, 0) == -1 && error_of(a) == 36);
	key = a << 16 | 17;
	CHECK(call((uint32_t) key, 0, 9, 0) == 0);
	set(a);
	CHECK(call((uint32_t) key, 2, 9, 4) == 0 && call((uint32_t) key, 4, 9, 0) == -2);
	run_job();
	CHECK(call((uint32_t) key, 4, 9, 0) == 1 && error_of(a) == 61);
	call((uint32_t) key, 8, 9, 0);
	CHECK(call((uint32_t) a << 16 | 7, 0x0a000008, 21, 0) == -1 && error_of(a) == 61);
	call(12, (uint32_t) a, 0, 0);
	/* Closed before it is made */
	i = closed;
	a = new_socket();
	CHECK(call((uint32_t) a << 16 | 7, 0x0a000007, 21, 0) == -2 && call(12, (uint32_t) a, 0, 0) == 0);
	run_job();
	CHECK(closed == i + 1 && tcpip_connections() == 0);

	/* select() with a socket that is gone */
	CHECK(call(5 << 16 | 17, 0, 6, 0) == 0);
	set(5);
	CHECK(call(5 << 16 | 17, 1, 6, 4) == 0 && call(5 << 16 | 17, 4, 6, 0) == -1);

	/* Names, in EBCDIC */
	memcpy(in, "\246\246\246\113\205\247\201\224\227\223\205\113\203\226\224\100\100", 17);
	CHECK(call(4, 0, 0, 17) == AGAIN && call(4, 0, 0, 17) == AGAIN);
	run_job();
	CHECK(call(4, 0, 0, 17) == 0x01020304 && resolves == 1);
	memcpy(in, "\361\362\113\360\113\360\113\371", 8);
	CHECK(call(4, 0, 0, 8) == 0x0c000009 && resolves == 1);

	/* Every socket taken, then an IPL */
	for (i = 0; (a = new_socket()) > 0; i++)
		;
	CHECK(i == 62 && call(3, 0, 0, 0) == 24 && port_open == 8080);
	tcpip_reset();
	CHECK(port_open == 0 && new_socket() == 1);
	tcpip_allow(0, 0, 0);
	CHECK(!sim_tcpip_on());
	printf(wrong ? "%d wrong\n" : "all right\n", wrong);
	return wrong != 0;
}
